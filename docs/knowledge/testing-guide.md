# 测试指南

本文记录 disk_manager 的测试覆盖、Mock 策略与 Fuzz 目标。构建命令见 `AGENTS.md`。

## 单元测试

`test/unittest/BUILD.gn` 聚合 group `disk_manager_ut`，目标数以 BUILD.gn 为准（随需求动态变化，勿在文档写死）。

### 测试目标与覆盖模块

| 目标 | 覆盖模块 |
|------|----------|
| `block_info_test` / `block_info_table_test` | BlockInfo / BlockInfoTable |
| `disk_config_test` | DiskConfig |
| `disk_manager_client_test` | DiskManagerClient |
| `disk_manager_common_event_publisher_test` | CommonEventPublisher（含异常卷广播字段断言） |
| `disk_manager_dfx_test` / `disk_manager_dfx_types_test` | DFX 聚合 / DFX 类型（含 opDiag 解析） |
| `disk_manager_provider_test` | DiskManagerProvider（鉴权、弹窗授权） |
| `disk_manager_radar_test` / `hi_audit_test` | Radar + HiAudit |
| `disk_manager_server_test` | DiskManager（源文件 disk_manager_test.cpp，覆盖挂载策略/分区/加密卷） |
| `disk_test` / `volume_core_test` / `volume_external_test` | 基础 Parcelable |
| `crypt_param_test` / `mount_param_test` | CryptParam / MountParam |
| `external_disk_info_test` / `external_volume_info_test` | 外部存储查询 Parcelable |
| `partition_table_parser_test` / `partition_types_test` | 分区表解析 / PartitionInfo 等 |
| `pc_encryption_adapter_test` / `usb_fuse_adapter_test` | dlopen 适配器 |
| `edm_adapter_test` | EdmAdapter（挂载拦截/刻录管控） |
| `sysfs_reader_test` | sysfs 直读 |
| `storage_daemon_adapter_test` / `storage_daemon_proxy_test` | StorageDaemonAdapter / Proxy（车机下另编入 `storage_daemon_adapter_cdc_test.cpp`：超时码透传、磁盘类型登记表、按端口复位） |
| `usb_hub_ctl_test` | UsbHubCtl / UsbdCdcClient（仅 `car_device_enable` 定义并加入聚合 group） |
| `uevent_bootstrap_test` / `uevent_env_parser_test` | UeventBootstrap / UeventEnvParser |
| `voldata_uuid_store_test` | VoldataUuidStore |

### Mock 注入技巧

`disk_manager_server_test` 通过 `defines` 做符号替换注入 mock，并开启 `sanitize = { integer_overflow, cfi, cfi_cross_dso }`（编译了 disk_manager.cpp 的 UT target 必须开 integer_overflow，防溢出用例假绿）：

```
defines = [
  "StorageDaemonAdapter=MockStorageDaemonAdapter",
  "UsbFuseAdapter=MockUsbFuseAdapter",
  "UeventBootstrap=MockUeventBootstrap",
  "dlopen=MockDlopen",
  "dlsym=MockDlsym",
  "dlclose=MockDlclose",
  "dlerror=MockDlerror",
]
```

`disk_manager_provider_test` 额外定义 `IPCSkeleton=MockIPCSkeleton`；`edm_adapter_test` 用 `mock_parameters.cpp` 替换 `system::GetParameter`（配合 mock_disk_manager）。部分测试用 `private = public` define 访问私有成员。

### 平台宏与测试

| define | 何时启用 | 测试影响 |
|--------|----------|----------|
| `PC_MANAGER` | target pc/2in1/tablet；unittest/BUILD.gn 按需追加 | 加密 U 盘用例须在该 define 下编译 |
| `CDC_STORAGE` | target car | DVR_USB 卷公共事件仅发布给 user 0 的用例；外卡超时与端口复位用例（`usb_hub_ctl_test`、`storage_daemon_adapter_cdc_test.cpp`、`uevent_bootstrap_test`/`disk_manager_test.cpp` 中带 `Cdc` 的用例，含发现期挂载前 Check） |
| `EDM_ADAPTER_ENABLE` | 部件含 customization_enterprise_device_management | edm_adapter_test 编译 |

## Fuzz 测试

`test/fuzztest/` 聚合 group `disk_manager_fuzztest`，目标数以 BUILD.gn 为准（随需求动态变化，勿在文档写死）。

| Fuzzer | 目标 |
|--------|------|
| `cryptparam_fuzzer` | CryptParam Parcelable |
| `disk_fuzzer` | Disk setter/getter + Marshalling/Unmarshalling |
| `diskmanagerprovider_fuzzer` | DiskManagerProvider::OnRemoteRequest（IPC code 随机） |
| `diskmanagerstub_fuzzer` | DiskManagerStub 全量 IPC code |
| `diskmanagerutils_fuzzer` | GetAnonyString/IsVolumeIdValid/IsDiskIdValid 等 |
| `externaldiskinfo_fuzzer` / `externalvolumeinfo_fuzzer` | 外部存储查询 Parcelable |
| `mountparam_fuzzer` | MountParam Parcelable |
| `partitiontableparser_fuzzer` | ParseSgdiskDump |
| `partitiontypes_fuzzer` | PartitionInfo 等 Parcelable |
| `ueventparser_fuzzer` | UeventEnvParser::Parse |
| `volumecore_fuzzer` / `volumeexternal_fuzzer` | VolumeCore + VolumeInfoStr / VolumeExternal |
| `dfxtypes_fuzzer` | DFX 类型（ParseOpDiagText/ParseOpDiagReport/DfxTruncate/跳过原因推导） |
| `voldatauuidstore_fuzzer` | VoldataUuidEntry::FromJson/ToJson 往返 + 只读查询 |
| `blockinfotable_fuzzer` | BlockInfoTable::ToJsonStringWithExtras / BlockInfo 序列化 / TryCopyByDiskId |
| `diskconfig_fuzzer` | DiskConfig::IsMatch（fnmatch 模式匹配） |
| `getdisksysinfo_fuzzer` | IPC code 54/55/56（sysPath 查询：序列号/通电次数/通电时长） |
| `volumebasicop_fuzzer` | IPC code 1-5（Mount/Unmount/Format/TryToFix/SetVolumeDescription，含 MountParam） |
| `cryptvolume_fuzzer` | IPC code 15-20（加密卷全流程：Bind/Create/Destroy/Unbind/MountVolumeByPath/UmountVolumeByPath，含 CryptParam） |
| `discop_fuzzer` | IPC code 40-44（光盘/刻录：Erase/Eject/CreateIsoImage/Burn/GetVolumeOpProcess） |
| `partitionop_fuzzer` | IPC code 46-49（分区管理：GetPartitionTable/Create/Delete/FormatPartition，含 PartitionParams/FormatParams） |)

统一配置：`cflags = ["-fno-lto", "-g", "-O0", "-Wno-unused-variable", "-fno-omit-frame-pointer"]`。

## Mock 层

`test/mock/` 提供两类 mock：

| 类型 | 示例 | 模式 |
|------|------|------|
| gmock 风格 | MockDiskManager、MockStorageDaemonAdapter、MockUsbFuseAdapter、MockBlockInfoTable、MockVoldataUuidStore、MockUeventBootstrap、MockPcEncryptionAdapter 等 | `MOCK_METHOD` + `GetInstance()` 单例 + 静态转发到 `*Impl` |
| 手写桩 | MockIPCSkeleton、MockDlfcn、MockParameters（system::GetParameter）、MockAccessTokenKit、MockSystemAbilityManager 等 | 静态成员变量注入返回值 |

`test/mock/uevent_bootstrap_mock/` 提供三个重定向头（db/disk/notification），供 `uevent_bootstrap_test` 编译时替换依赖。

**车机宏下的存量 uevent 用例**：`uevent_bootstrap_test` 在车机上同样定义 `CDC_STORAGE`，存量用例大量以 `WillOnce` 钉死 `GetDiskById`/`GetVolumeById` 调用次数。`CDC_STORAGE` 分支在发现链路上新增对这两个接口的调用，会让这些用例只在车机上失败；车机查磁盘类型走 `GetDiskTypeById`（fixture `SetUp` 已放开次数），改变发现行为的（如无分区整盘补挂载）在受影响用例里用 `#ifdef CDC_STORAGE` 补车机期望。

**车机超时用例的写法**：`UsbHubCtl::RunWithIoTimeout` 超时类用例用阻塞到手动放行的 worker 体（共享状态按值捕获）模拟卡住的 IO，超时断言后放行并等 worker 退出，避免残留 worker 占用端口计数；端口上限用例通过 `private = public` 调 `TryEnterIoTimeoutThread` 占满计数、析构时归还。usbd_cdc 报文校验用本地 `IPCObjectStub` 桩（经 samgr mock 的 `CheckSystemAbility` 返回），同受下文"上板配套性红线"约束。

samgr mock（`mock_system_ability_manager.cpp`）为**链接期符号替换**：编入测试目标 sources 后，进程内 `SystemAbilityManagerClient::GetSystemAbilityManager()` 一律走 `ISystemAbilityBase::sab` 静态注入（未注入返回 nullptr）。覆盖建连成功分支时，`GetSystemAbility` 返回本地 `IRemoteStub` mock 的 `AsObject()`：`iface_cast` 对本地 stub 走 `NewInstance` 非 proxy 分支，经 `AsInterface()` 虚调用返回 stub 自身，不依赖 proxy 侧 `BrokerDelegator` 注册；对 samgr 返回的远程 proxy 对象则查注册表，测试二进制未链 proxy 实现时必失败。该虚调用发生在系统 `libipc_single.z.so` 内，上板须保证配套（见"本地执行与板上部署"）。

**本地 stub mock 的死亡监听陷阱**：`IPCObjectStub::AddDeathRecipient` 恒返回 false（本地对象不支持死亡监听），而真实 proxy 场景注册成功返回 true。业务代码若检查 `AddDeathRecipient` 返回值，`StorageDaemonMock` 须 `MOCK_METHOD` 覆写该方法、fixture SetUp 注入 `ON_CALL ... Return(true)` 默认值，失败分支用例按需覆盖为 false。另注意 OHOS RefBase 语义：`Add/RemoveDeathRecipient` 形参为 `const sptr<DeathRecipient>&`，**裸指针传参会隐式构造临时 sptr，表达式结束即触发引用计数归零销毁对象**（随后成员接管即 UAF）——DeathRecipient 对象必须先由 sptr 接管再传参。

## 本地执行与板上部署

**qemu-user 复验**（无板验证手段，`--target-cpu arm`/`arm64` 二进制均可）：

```sh
# sysroot/lib 放齐依赖，libc.so 兼作 /lib/ld-musl-arm.so.1（arm64 同理）
qemu-arm-static -L <sysroot> out/rk3568/tests/unittest/disk_manager/disk_manager/<test> --gtest_filter=...
```

sysroot 关键依赖：`libc.so`（兼 loader）、`libc++.so`（prebuilts clang 对应架构目录，含 `std::__h` ABI）、`libutils.z.so`、`libipc_single.z.so`、`libipc_common.z.so`、`libsamgr_proxy.z.so`、hilog 系（libhilog/libsandboxlog/libhisysevent）、`libffrt.so`、`libbegetutil.z.so`、`libselinux.z.so`+`libpcre2.z.so`、faultloggerd 系（libunwinder/libfaultloggerd/libdfx_util/libdfx_procinfo/libbacktrace_local）、`libhitracechain.so`、`liblzma.z.so`、`libclang_rt.ubsan_minimal.so`（sanitize 构建时）。hilog 连接失败刷屏无害；读 hilog 输出或审计落盘的 DFX 用例（如 `*_ProxyNotReadyDfx_*`）在 qemu 下必失败，属环境限制非代码问题。

**上板配套性红线**：含本地 `IRemoteStub` mock 的测试二进制，**必须与板上系统 `libipc_single.z.so` 同源构建**。IPC 核心头 2026-03-24（AddRefreshRecipient）与 2026-04-18（`reserved1~10` 预留虚函数）两次插入虚函数，槽位已变：旧系统库内 `BrokerRegistration::NewInstance` 按旧 vtable 槽位虚调用 exe 内新头构造的 stub 对象（`IsProxyObject`/`AsInterface`），槽位错位即 SIGSEGV——症状为 `GetSystemAbility` mock 返回后立即 Signal 11，本地配套复验（任意架构）均无法复现。上板前核对源码 sync 时间晚于板上系统镜像构建时间时，先用最新镜像环境跑一遍 mock 成功路径用例。

## 修改前检查

- 新增的类/函数是否有对应 UT？
- Mock 注入是否正确（defines 符号替换 vs 重定向头 vs 手写桩）？
- Fuzz 是否覆盖了新的 Parcelable 或解析函数？
- 平台特有逻辑（PC_MANAGER/CDC_STORAGE/EDM）是否在对应 define 下测试？
- 上板跑含本地 Stub mock 的用例时，二进制与板上系统 IPC 库是否同源配套？

## 构建命令

```sh
# 标准构建（源码根目录执行，含 disk_manager 与 disk_manager_test 目标）
./build.sh --product-name rk3568 --ccache --build-target disk_manager disk_manager_test --target-cpu arm --gn-args allow_sanitize_debug=true
# 构建单个测试目标（快捷方式）
prebuilts/build-tools/linux-x86/bin/ninja -C out/rk3568 disk_manager_server_test
prebuilts/build-tools/linux-x86/bin/ninja -C out/rk3568 DiskFuzzTest
```
