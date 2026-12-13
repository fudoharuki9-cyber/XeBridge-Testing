// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "report.h"

#import <CoreGraphics/CoreGraphics.h>
#import <Foundation/Foundation.h>
#import <IOKit/IOKitLib.h>
#import <Metal/Metal.h>
#import <IOSurface/IOSurface.h>
#import <dispatch/dispatch.h>

#include <string.h>
#include <sys/sysctl.h>

static bool read_sysctl(const char *name, char *value, size_t capacity)
{
    size_t size = capacity;
    return sysctlbyname(name, value, &size, NULL, 0) == 0 &&
           size > 0 && size <= capacity && value[size - 1] == '\0';
}

static bool pci_property(io_registry_entry_t entry, CFStringRef key, uint32_t *value)
{
    CFTypeRef property = IORegistryEntryCreateCFProperty(entry, key, kCFAllocatorDefault, 0);
    if (!property) {
        return false;
    }

    bool valid = false;
    if (CFGetTypeID(property) == CFDataGetTypeID()) {
        CFDataRef bytes = (CFDataRef)property;
        CFIndex length = CFDataGetLength(bytes);
        if (length > 0 && length <= 4) {
            uint8_t data[4] = {0};
            CFDataGetBytes(bytes, CFRangeMake(0, length), data);
            *value = xe_little_endian(data);
            valid = true;
        }
    }
    CFRelease(property);
    return valid;
}

static bool read_pci_id(io_registry_entry_t entry, XeGPU *gpu)
{
    uint32_t vendor, device;
    if (!pci_property(entry, CFSTR("vendor-id"), &vendor) || vendor > UINT16_MAX ||
        !pci_property(entry, CFSTR("device-id"), &device) || device > UINT16_MAX) {
        return false;
    }
    gpu->vendor = (uint16_t)vendor;
    gpu->device = (uint16_t)device;
    return true;
}

static bool collect_services(io_registry_entry_t entry, XeGPU *gpu, unsigned depth)
{
    io_iterator_t children = IO_OBJECT_NULL;
    if (depth == 32 || IORegistryEntryGetChildIterator(entry, kIOServicePlane, &children) != KERN_SUCCESS) {
        return false;
    }

    bool complete = true;
    io_registry_entry_t child;
    while ((child = IOIteratorNext(children))) {
        // Descend through the GPU's services, stopping at any other PCI device.
        if (!IOObjectConformsTo(child, "IOPCIDevice")) {
            gpu->framebuffer |= IOObjectConformsTo(child, "IOFramebuffer");
            gpu->accelerator |= IOObjectConformsTo(child, "IOAccelerator") ||
                                IOObjectConformsTo(child, "IOAccelerator2");
            if (!collect_services(child, gpu, depth + 1)) {
                complete = false;
            }
        }
        IOObjectRelease(child);
    }
    bool valid = IOIteratorIsValid(children);
    IOObjectRelease(children);
    return complete && valid;
}

static void collect_pci(XeReport *report)
{
    io_iterator_t devices = IO_OBJECT_NULL;
    if (IOServiceGetMatchingServices(kIOMainPortDefault, IOServiceMatching("IOPCIDevice"),
                                     &devices) != KERN_SUCCESS) {
        report->pci_status = "unavailable";
        return;
    }

    bool partial = false;
    io_registry_entry_t entry;
    while ((entry = IOIteratorNext(devices))) {
        uint32_t code;
        if (!pci_property(entry, CFSTR("class-code"), &code)) {
            partial = true;
        } else if (xe_display_class(code)) {
            XeGPU gpu = {0};
            if (report->gpu_count == XE_MAX_GPUS || !read_pci_id(entry, &gpu)) {
                partial = true;
            } else {
                uint32_t revision;
                gpu.revision_known = pci_property(entry, CFSTR("revision-id"), &revision)
                                     && revision <= UINT8_MAX;
                if (gpu.revision_known) {
                    gpu.revision = (uint8_t)revision;
                }
                gpu.services_known = collect_services(entry, &gpu, 0);
                report->gpus[report->gpu_count++] = gpu;
            }
        }
        IOObjectRelease(entry);
    }
    report->pci_status = partial || !IOIteratorIsValid(devices) ? "partial" : "collected";
    IOObjectRelease(devices);
}

static void collect_displays(XeReport *report)
{
    CGDirectDisplayID displays[XE_MAX_DISPLAYS + 1];
    uint32_t count = 0;
    if (CGGetActiveDisplayList(XE_MAX_DISPLAYS + 1, displays, &count) != kCGErrorSuccess) {
        report->display_status = "unavailable";
        return;
    }

    bool partial = count > XE_MAX_DISPLAYS;
    for (uint32_t i = 0; i < count && i < XE_MAX_DISPLAYS; i++) {
        CGDisplayModeRef mode = CGDisplayCopyDisplayMode(displays[i]);
        if (!mode) {
            partial = true;
            continue;
        }
        report->displays[report->display_count++] = (XeDisplay){
            .width = CGDisplayModeGetWidth(mode), .height = CGDisplayModeGetHeight(mode),
            .pixel_width = CGDisplayModeGetPixelWidth(mode), .pixel_height = CGDisplayModeGetPixelHeight(mode),
            .refresh_hz = CGDisplayModeGetRefreshRate(mode), .internal = CGDisplayIsBuiltin(displays[i]) != 0
        };
        CGDisplayModeRelease(mode);
    }
    report->display_status = partial ? "partial" : "collected";
}

static bool metal_device_matches(id<MTLDevice> device, bool *accelerator)
{
    *accelerator = false;
    if (device.registryID == 0) {
        return false;
    }
    io_registry_entry_t entry = IOServiceGetMatchingService(
        kIOMainPortDefault, IORegistryEntryIDMatching(device.registryID));
    while (entry != IO_OBJECT_NULL) {
        *accelerator |= IOObjectConformsTo(entry, "IOAccelerator") ||
                        IOObjectConformsTo(entry, "IOAccelerator2");
        if (IOObjectConformsTo(entry, "IOPCIDevice")) {
            XeGPU gpu = {0};
            uint32_t code;
            bool matches = pci_property(entry, CFSTR("class-code"), &code) &&
                           xe_display_class(code) && read_pci_id(entry, &gpu) && xe_target_gpu(&gpu);
            IOObjectRelease(entry);
            return matches;
        }
        io_registry_entry_t parent = IO_OBJECT_NULL;
        kern_return_t result = IORegistryEntryGetParentEntry(entry, kIOServicePlane, &parent);
        IOObjectRelease(entry);
        if (result != KERN_SUCCESS) {
            break;
        }
        entry = parent;
    }
    return false;
}

static const char *complete_commands(id<MTLCommandBuffer> commands)
{
    dispatch_semaphore_t finished = dispatch_semaphore_create(0);
    if (!finished) {
        return "resource_failed";
    }
    [commands addCompletedHandler:^(id<MTLCommandBuffer> completed) {
        (void)completed;
        dispatch_semaphore_signal(finished);
    }];
    [commands commit];
    if (dispatch_semaphore_wait(finished, dispatch_time(DISPATCH_TIME_NOW, 5 * NSEC_PER_SEC))) {
        return "timeout";
    }
    return commands.status == MTLCommandBufferStatusCompleted ? NULL : "command_failed";
}

static const char *draw_pixels(id<MTLDevice> device)
{
    static NSString *const source =
        @"#include <metal_stdlib>\n"
         "using namespace metal;\n"
         "vertex float4 vertex_main(uint i [[vertex_id]]) {"
         "  const float2 v[] = {float2(-1,-1),float2(3,-1),float2(-1,3)};"
         "  return float4(v[i],0,1);"
         "}\n"
         "fragment float4 fragment_main() { return float4(1,0,1,1); }\n";

    id<MTLLibrary> library = [device newLibraryWithSource:source options:nil error:NULL];
    if (!library) {
        return "shader_compile_failed";
    }
    MTLRenderPipelineDescriptor *pipeline = [[MTLRenderPipelineDescriptor alloc] init];
    pipeline.vertexFunction = [library newFunctionWithName:@"vertex_main"];
    pipeline.fragmentFunction = [library newFunctionWithName:@"fragment_main"];
    pipeline.colorAttachments[0].pixelFormat = MTLPixelFormatRGBA8Unorm;
    if (!pipeline.vertexFunction || !pipeline.fragmentFunction) {
        return "shader_compile_failed";
    }
    id<MTLRenderPipelineState> state = [device newRenderPipelineStateWithDescriptor:pipeline error:NULL];
    if (!state) {
        return "pipeline_failed";
    }

    const NSUInteger size = 4, stride = 256;
    MTLTextureDescriptor *descriptor = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:
        MTLPixelFormatRGBA8Unorm width:size height:size mipmapped:NO];
    descriptor.storageMode = MTLStorageModePrivate;
    descriptor.usage = MTLTextureUsageRenderTarget;
    id<MTLTexture> texture = [device newTextureWithDescriptor:descriptor];
    id<MTLBuffer> buffer = [device newBufferWithLength:stride * size options:MTLResourceStorageModeShared];
    id<MTLCommandQueue> queue = [device newCommandQueue];
    id<MTLCommandBuffer> commands = [queue commandBuffer];
    if (!texture || !buffer || !commands) {
        return "resource_failed";
    }

    MTLRenderPassDescriptor *pass = [MTLRenderPassDescriptor renderPassDescriptor];
    pass.colorAttachments[0].texture = texture;
    pass.colorAttachments[0].loadAction = MTLLoadActionClear;
    pass.colorAttachments[0].clearColor = MTLClearColorMake(0, 0, 0, 0);
    pass.colorAttachments[0].storeAction = MTLStoreActionStore;
    id<MTLRenderCommandEncoder> render = [commands renderCommandEncoderWithDescriptor:pass];
    if (!render) {
        return "encoder_failed";
    }
    [render setRenderPipelineState:state];
    [render drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
    [render endEncoding];

    id<MTLBlitCommandEncoder> copy = [commands blitCommandEncoder];
    if (!copy) {
        return "encoder_failed";
    }
    [copy copyFromTexture:texture sourceSlice:0 sourceLevel:0 sourceOrigin:MTLOriginMake(0, 0, 0)
               sourceSize:MTLSizeMake(size, size, 1) toBuffer:buffer destinationOffset:0
    destinationBytesPerRow:stride destinationBytesPerImage:0];
    [copy endEncoding];

    const char *command_error = complete_commands(commands);
    if (command_error) {
        return command_error;
    }

    const uint8_t *bytes = buffer.contents;
    if (!bytes) {
        return "resource_failed";
    }
    for (NSUInteger y = 0; y < size; y++) {
        for (NSUInteger x = 0; x < size; x++) {
            const uint8_t *pixel = bytes + stride * y + x * 4;
            if (pixel[0] != 255 || pixel[1] != 0 || pixel[2] != 255 || pixel[3] != 255) {
                return "pixel_mismatch";
            }
        }
    }
    return "pixels_verified";
}

static const char *compute_values(id<MTLDevice> device)
{
    static NSString *const source =
        @"#include <metal_stdlib>\n"
         "using namespace metal;\n"
         "kernel void probe(device uint *output [[buffer(0)]], uint i [[thread_position_in_grid]]) {"
         "  if (i < 64) output[i] = ((i + 1u) * 0x9e3779b9u) ^ 0xa5a55a5au;"
         "}\n";

    id<MTLLibrary> library = [device newLibraryWithSource:source options:nil error:NULL];
    id<MTLFunction> function = [library newFunctionWithName:@"probe"];
    if (!function) {
        return "shader_compile_failed";
    }

    id<MTLComputePipelineState> state = [device newComputePipelineStateWithFunction:function error:NULL];
    if (!state || !state.maxTotalThreadsPerThreadgroup) {
        return "pipeline_failed";
    }

    const NSUInteger count = 64;
    id<MTLBuffer> buffer = [device newBufferWithLength:count * sizeof(uint32_t)
                                             options:MTLResourceStorageModeShared];
    id<MTLCommandQueue> queue = [device newCommandQueue];
    id<MTLCommandBuffer> commands = [queue commandBuffer];
    if (!buffer.contents || !commands) {
        return "resource_failed";
    }
    memset(buffer.contents, 0, count * sizeof(uint32_t));

    id<MTLComputeCommandEncoder> compute = [commands computeCommandEncoder];
    if (!compute) {
        return "encoder_failed";
    }
    NSUInteger group_width = MIN(count, state.maxTotalThreadsPerThreadgroup);
    [compute setComputePipelineState:state];
    [compute setBuffer:buffer offset:0 atIndex:0];
    [compute dispatchThreadgroups:MTLSizeMake((count + group_width - 1) / group_width, 1, 1)
            threadsPerThreadgroup:MTLSizeMake(group_width, 1, 1)];
    [compute endEncoding];

    const char *command_error = complete_commands(commands);
    if (command_error) {
        return command_error;
    }
    const uint32_t *values = buffer.contents;
    if (!values) {
        return "resource_failed";
    }
    for (NSUInteger i = 0; i < count; i++) {
        uint32_t expected = ((uint32_t)(i + 1) * UINT32_C(0x9e3779b9)) ^ UINT32_C(0xa5a55a5a);
        if (values[i] != expected) {
            return "value_mismatch";
        }
    }
    return "values_verified";
}

static id<MTLDevice> select_target(const char **status, bool *accelerator)
{
    id<MTLDevice> match = nil;
    *status = "no_matching_metal_device";
    *accelerator = false;
    for (id<MTLDevice> device in MTLCopyAllDevices()) {
        bool path;
        if (metal_device_matches(device, &path)) {
            if (match) {
                *status = "ambiguous_target";
                *accelerator = false;
                return nil;
            }
            match = device;
            *status = "unique_pci_match";
            *accelerator = path;
        }
    }
    return match;
}

// CoreGraphics reports the display's current Metal device. This is a routing
// observation only. No drawable is obtained and no content is presented.
static void report_routes(id<MTLDevice> target)
{
    CGDirectDisplayID displays[XE_MAX_DISPLAYS + 1];
    uint32_t count = 0, resolved = 0, matches = 0, builtins = 0;
    if (CGGetActiveDisplayList(XE_MAX_DISPLAYS + 1, displays, &count) != kCGErrorSuccess ||
        count > XE_MAX_DISPLAYS) {
        fputs(",\"display_routes\":\"unavailable\"", stdout);
        return;
    }
    for (uint32_t i = 0; i < count; i++) {
        id<MTLDevice> device = CGDirectDisplayCopyCurrentMetalDevice(displays[i]);
        if (!device.registryID) continue;
        resolved++;
        if (target && device.registryID == target.registryID) {
            matches++;
            if (CGDisplayIsBuiltin(displays[i])) builtins++;
        }
    }
    printf(",\"display_routes\":\"%s\",\"active_displays\":%u,\"resolved_displays\":%u",
           count == resolved ? "collected" : "partial", count, resolved);
    if (target) {
        printf(",\"target_displays\":%u,\"target_builtin_displays\":%u", matches, builtins);
    }
}

int xe_graphics_path(void)
{
    @autoreleasepool {
        const char *status;
        bool accelerator;
        id<MTLDevice> target = select_target(&status, &accelerator);
        NSDictionary *properties = @{
            (id)kIOSurfaceWidth: @64, (id)kIOSurfaceHeight: @4,
            (id)kIOSurfaceBytesPerElement: @4, (id)kIOSurfaceBytesPerRow: @256,
            (id)kIOSurfacePixelFormat: @(0x42475241u) // BGRA
        };
        IOSurfaceRef surface = IOSurfaceCreate((__bridge CFDictionaryRef)properties);
        bool layout = surface && IOSurfaceGetWidth(surface) == 64 && IOSurfaceGetHeight(surface) == 4 &&
                      IOSurfaceGetBytesPerRow(surface) == 256 && IOSurfaceGetAllocSize(surface) >= 1024;
        const char *result = "skipped";
        if (layout && target && accelerator) {
            MTLTextureDescriptor *desc = [MTLTextureDescriptor
                texture2DDescriptorWithPixelFormat:MTLPixelFormatBGRA8Unorm width:64 height:4 mipmapped:NO];
            desc.storageMode = target.hasUnifiedMemory ? MTLStorageModeShared : MTLStorageModeManaged;
            desc.usage = MTLTextureUsageShaderRead;
            id<MTLTexture> texture = [target newTextureWithDescriptor:desc iosurface:surface plane:0];
            result = texture && texture.iosurface == surface && texture.iosurfacePlane == 0 &&
                     texture.width == 64 && texture.height == 4 ? "imported" : "import_failed";
        }
        if (surface) CFRelease(surface);
        printf("{\"schema_version\":1,\"report_type\":\"graphics_path\",\"metal\":\"%s\","
               "\"accelerator_in_path\":%s,\"surface_layout\":%s,\"texture\":\"%s\","
               "\"submitted\":false", status, accelerator ? "true" : "false",
               layout ? "true" : "false", result);
        report_routes(target);
        puts("}");
        return fflush(stdout) == EOF || ferror(stdout) ? 1 : 0;
    }
}

static void test_metal(XeReport *report, bool run_draw, bool run_compute)
{
    const char *unavailable;
    bool accelerator;
    id<MTLDevice> match = select_target(&unavailable, &accelerator);
    if (run_draw) {
        report->metal_status = match ? draw_pixels(match) : unavailable;
    }
    if (run_compute) {
        if (!strcmp(report->metal_status, "timeout")) {
            report->metal_compute_status = "skipped_after_draw_timeout";
        } else {
            report->metal_compute_status = match ? compute_values(match) : unavailable;
        }
    }
}

void xe_collect_mac(XeReport *report, bool run_metal, bool run_compute)
{
    @autoreleasepool {
        char raw[128];
        if (read_sysctl("kern.osproductversion", raw, sizeof(raw)) && xe_valid_version(raw)) {
            snprintf(report->os, sizeof(report->os), "%.*s", 11, raw);
        }
        if (read_sysctl("kern.osversion", raw, sizeof(raw)) && xe_valid_build(raw)) {
            snprintf(report->build, sizeof(report->build), "%.*s", 10, raw);
        }
        if (read_sysctl("machdep.cpu.brand_string", raw, sizeof(raw))) {
            xe_intel_cpu_model(raw, report->cpu);
        }
        collect_pci(report);
        collect_displays(report);
        if (run_metal || run_compute) {
            test_metal(report, run_metal, run_compute);
        }
    }
}
