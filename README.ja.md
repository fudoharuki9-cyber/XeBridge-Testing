# XeBridge Testing — 実機診断協力募集

Intel Iris Xe向けmacOSドライバーの研究プロジェクトです。現在は読み取り中心の診断段階で、GPUアクセラレーションを実現したものではありません。

対象は第11世代Intel Tiger Lake（物理PCI ID 8086:9A49）、特にSurface Pro 8 / Pro 7+。既存のmacOS 15 / 26（Intel版）またはLinux環境を使います。検証だけのためにOSを入れ直す必要はありません。

## 初回テスト

既存のコンパイラ環境でソースを確認してから `make` と `make test` を実行してください（テストにはPython 3が必要です）。

macOSでは `umask 077; ./build/xebridge-diag > baseline.json`、Linuxでは `umask 077; ./build/xebridge-diag --pci-preflight > pci.json` を実行します。

管理者権限、kextの導入、SIP変更、EFI変更、再起動、Metal負荷テストは初回募集の対象外です。権限が不足する場合は無理に進めないでください。結果は自動送信されません。

GitHubのHardware baselineフォームで、機種名、物理PCI ID、OS、既存グラフィックス構成と、確認済みJSONのみを報告してください。EFIや生ログ、個人情報は不要です。公開に同意する情報だけを共有してください。

コードの大部分はCodex / ChatGPTによるAI開発です。専門家の独立監査、XeBridgeによる実GPU描画、120 Hz表示は未確認です。今回のソース限定版はLinux x86_64（GCC 14.2.0）でビルド・C単体テスト5種・CLIテストに合格しました。分離版のmacOSビルドは未確認です。ライセンスはPolyForm Noncommercial 1.0.0です。
