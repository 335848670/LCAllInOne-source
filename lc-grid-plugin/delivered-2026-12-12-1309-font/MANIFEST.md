# 插件版本留档（2026-12-12）

## 用户确认能进的基线
- 文件：../known-good/LCGridAll-known-good-2026-12-12-1258.dylib
- 来源：用户 2026-12-12 12:58（Asia/Shanghai）上传的 LC.dylib，并说“这个版本可以”
- 大小：284040 字节
- SHA-256：171972a22f061393b0e13c7b23a60b82b9e5e04f8586b394ec7bc03d09a56358
- 后续修复只在此基线小步改；再出现进不去/黑屏，先原样发回此文件，不要靠重编猜测恢复。

## 13:09 字体清晰版三件套（用户尚未确认实测）
- LCGridAll.dylib：284184 字节，SHA-256 0332a0f887f0cba9359b9409a826e3b50dd578e246cc402d4b44f21582497a5a
- LCSimpleGrid-v11.18.1.dylib：158352 字节，SHA-256 23d7ab2be6a80002ee2284b4b063ffaeb0bf27c6f8c7a0a771e92caf63178f72
- LCSourcesGrid.dylib：193232 字节，SHA-256 c8cb7e97ddfc848560ccf982810fe9e79ea1b160a0a3de405365037fa44f0530
- 用户原话：改字体显示问题“就基本好了”，App 页字体也要一起改。字体版是否正常、源列表大退后是否还重载、卸载/恢复数据是否正常，均未确认。
- 合并版与两个独立版不要同时安装；每次修改三件套分别发。无版本号的 LCSimpleGrid.dylib 是旧文件，不要当最新版发。
