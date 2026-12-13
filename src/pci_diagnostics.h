// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#ifndef XEBRIDGE_PCI_DIAGNOSTICS_H
#define XEBRIDGE_PCI_DIAGNOSTICS_H

// Return a JSON preflight report via stdout. A null path requests Linux sysfs.
int xe_run_pci_preflight(const char *path);
#endif
