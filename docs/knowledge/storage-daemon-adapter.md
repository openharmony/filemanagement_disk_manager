# storage_daemon 适配与性能边界

本文记录 disk_manager 与 storage_daemon 的 IPC 契约、加密 U 盘流程、纯透传适配层、死亡监听、动态 so 扩展，以及框架层与工具层的性能边界。DFX 见 `service-and-dfx.md`，约束陷阱见 `constraints-and-traps.md`。

## IStorageDaemon IPC 契约

`IStorageDaemon`（`istorage_daemon.h`）的方法与 IPC code（数量随需求增长，以头文件为准），描述符 `u"OHOS.StorageDaemon.IStorageDaemon"`。disk_manager 通过 `StorageDaemonAdapter::GetInstance()` 获取 SA 5004（storage_daemon）的代理。**IPC code 数值须与 storage_daemon 侧保持一致，禁止擅改**。

### 重操作（耗时由设备 I/O 决定）

| IPC code | 方法 | 内核工具 |
|----------|------|----------|
| 203 | ReadPartitionTable | sgdisk dump |
| 204 | Mount | mount syscall |
| 205 | Unmount | umount syscall |
| 206 | FormatVolume | mkfs |
| 207 | Check | fsck |
| 208 | Repair | fsck |
| 209 | SetLabel | tune2fs/e2label |
| 210 | ReadMetadata | blkid |
| 212 | Partition | parted/sgdisk |
| 215 | CreatePartition | sgdisk |
| 216 | DeletePartitionInfo | sgdisk |
| 217 | FormatPartition | mkfs |
| 254 | Erase | 擦除光盘 |
| 255 | Eject | eject |
| 256 | CreateIsoImage | mkisofs |
| 257 | Burn | growisofs |
| 263 | ExecuteCommand | 通用命令通道（loopctl/cryptsetup 等，见下文） |

### 轻操作（节点/查询类）

| IPC code | 方法 | 语义 |
|----------|------|------|
| 45 | QueryUsbIsInUse | 查询挂载路径是否被占用（内置数据盘卸载前置） |
| 201 | CreateBlockDeviceNode | mknod |
| 202 | DestroyBlockDeviceNode | unlink |
| 211 | MountFuseDevice | FUSE 挂载 |
| 213 | GetBlockInfoByType | JSON 查询 |
| 251 | GetCapacity | statvfs |
| 253 | QueryCDStatus | ioctl CDROM_DRIVE_STATUS |
| 258 | GetVolumeOpProcess | 异步刻录进度 |
| 261 | GetDiskSize | ioctl |
| 264 | CreateDmLinear | device-mapper linear 设备 |
| 269 | GetBurnFileList | 分页枚举刻录文件列表（burn 前收集） |

注：259（VerifyBurnData）在枚举中预留，disk_manager 侧暂无 proxy 方法。

**GetBlockInfoByType 载荷的 vendor 语义**：BlockInfo.vendor 为 daemon `ScanDevice::GetVendor` 的**原始值**——MMC/SD 设备是 manfid 十六进制原文（如 `"0x03"`，非厂商名），其余设备是 SCSI vendor 串。manfid→厂商名的转换在本仓 `uevent_bootstrap::ResolveVendorForDisplay` 完成（单仓转换策略：仅对外呈现时转换，见 `disk-volume-lifecycle.md` vendor 呈现节）。

## 框架层与工具层的时间边界

disk_manager 自身不含 `main()`、不 fork 工具进程，所有重操作经 `StorageDaemonAdapter` IPC 转发给 storage_daemon 执行内核工具。定位性能耗时时必须区分**框架层开销**与**工具执行耗时**。

`StorageDaemonAdapter` 每个方法有 `LOGI("Xxx enter")` / `LOGI("Xxx exit ret=...")` 成对日志：

```
IpcDfxScope START
  │  ← 框架层开销（锁竞争、状态查询、路径构造、voldata 映射、DFX 上报）
  │
adapter LOGI enter
  │  ← 工具执行耗时（IPC 往返 + storage_daemon fork 工具 + 内核 I/O）
  │
adapter LOGI exit
```

| 时间段 | 归属 | 定位方式 |
|--------|------|----------|
| IpcDfxScope START → adapter enter | 框架层 | 排查锁竞争、diskConfigList_/diskPartsSnapshot_ 规模 |
| adapter enter → adapter exit | 工具执行 | 排查设备 I/O、工具进程（storage_daemon 侧） |

**不得删除 adapter 的 enter/exit 日志**——这是当前唯一的耗时边界标记。

### 边界日志规则（所有进程/模块边界适用）

凡跨越边界的调用（外部调用进来、本进程调用外部），入口出口必须打日志，格式与本仓 `storage_daemon_adapter.cpp`、`uevent_bootstrap.cpp` 一致：

- 入口：`<接口名> enter`（外部调用进来的加 `external=<来源接口>`），后接全部入参；
- 出口：`<接口名> exit ret=<结果>`，失败路径用 LOGE 带错误码；
- 敏感字段（uuid/path/sn）照常 `GetAnonyString` 脱敏。

意义：enter/exit 配对是耗时归因（上表）与调用链追踪的唯一依据；新写边界代码若不打，后续性能问题无法归因框架层还是工具层。

## StorageDaemonAdapter 纯透传层

`StorageDaemonAdapter` 是单例 + `NoCopyable`，每个方法结构：`EnsureProxyReady(proxy)`（锁内拷贝代理副本）→ 锁外 `proxy->Xxx(...)` → `LOGI enter/exit`。连接管理防竞争设计：`Connect` 三段式（锁内查缓存 → 锁外 samgr 建连 → 锁内双检发布，竞态败者移除自己刚创建的 death recipient）；`EnsureProxyReady` 缓存未命中时锁外建连、成功后锁内再取副本（防建连瞬间死亡回调置空）。

| 特征 | 说明 |
|------|------|
| 无缓存 | 每次调用都走 IPC |
| 无重试 | 失败即返回 |
| 无超时 | 适配层不计时：超时由业务层实现（如 `WaitForPartitionDone` 的 `partitionCv_.wait_until`）；车机由 storage_daemon 对外卡操作限时，适配层只处理超时码（见"车机外卡超时与 USB 端口复位"节） |
| 无计时 | 仅 enter/exit LOGI 标记时间边界 |
| 错误映射 | `FinishDaemonOp`/`FinishMetadataOp` 在 `ret != E_OK` 时上报 fault |

## 加密 U 盘流程（PC_MANAGER 专属）

调用方为外部 crypto_usb_mgr 服务（uid 7060，**不归本仓管**），六个 IDL IPC（code 15-20）在 provider 层共享 `cryptVolMutex_` 串行执行：

| 步骤 | IDL code | 实现 | daemon 通道 |
|------|----------|------|-------------|
| 1. BindBlockLoopDev | 15 | `loopctl --oh -f -o {offset} --sizelimit {sizeLimit} --show /dev/block/{diskId}`，创建 volId=`vol-crypt-{loopN}` 的卷（UNMOUNTED） | ExecuteCommand(263) |
| 2. CreateDmCryptVolume | 16 | `cryptsetup open --type {type} ...`，写入卷的 mapperPath | ExecuteCommand(263) |
| 3. MountVolumeByPath | 19 | `LookupVolumeByCryptPath`（loopPath 或 mapperPath 匹配）→ InitVolume(blkid) → daemon Mount | 210/204 |
| 4. UmountVolumeByPath | 20 | daemon Unmount | 205 |
| 5. DestroyDmCryptVolume | 17 | `cryptsetup close {mapper}` | ExecuteCommand(263) |
| 6. UnbindBlockLoopDev | 18 | `loopctl -d {loopPath}` | ExecuteCommand(263) |

- 步骤 1/2 幂等：`IsVolumeBind` 已绑定直接返回成功；mapper 已存在跳过 cryptsetup。
- loopPath 必须以 `/dev/block/` 开头；mapperName 须匹配 `^[A-Za-z0-9]{1,127}$`。
- CryptParam：type/cipher/keySize/keyFile。错误码 1901-1906。
- 与 `PcEncryptionAdapter`（dlopen 查询卷加密状态，追加到 Disk.extraInfo）是两条独立链路：前者执行加密卷的解锁挂载，后者只读查询加密状态。

## uevent 发现路径串行同步

`DiscoverPartitionsAndVolumes` 中 `ReadPartitionTable` + 每分区 `CreateBlockDeviceNode` + `ReadMetadata` + 可选 `Mount`/`Format` 是**串行同步**调用，无并发/批量化。多分区磁盘发现耗时 ≈ 分区数 × (blkid + mount) 单次耗时。禁止在此串行链路中插入额外的 storage_daemon IPC 或阻塞操作。

**唯一例外（车机需求）**：`CDC_STORAGE` 下每个外置卷自动挂载前串行插入一次 `Check`（207，autoFix=true，见 `disk-volume-lifecycle.md`）。fsck 耗时随卡容量和损坏程度增长，车机上 storage_daemon 对检查与修复合计限时 60s，超时后 fsck 仍在后台运行（残余风险见 `constraints-and-traps.md`）；期间 storage_daemon 的 netlink 线程同步等待 `OnBlockDiskUevent` 返回，后续 uevent 排队。

## 车机外卡超时与 USB 端口复位（CDC_STORAGE）

车机劣质/慢速外卡会让 sgdisk、blkid、fsck 等长时间卡在内核 IO 上，进而卡住串行的 uevent 链路。车机上由 storage_daemon 对外卡操作限时（实现与超时值见 storage_service 仓 `disk-volume-lifecycle.md`），超时返回 `E_TIMEOUT_MOUNT`（13601719）；disk_manager 据此给卡住的盘所在的 USB hub 端口下电再上电，让设备重新枚举、释放卡住的 IO，再经 remove/add 重走发现流程。

### 适配层对超时码的处理

| 方法 | 返回给业务层 | 复位端口 |
|------|-------------|----------|
| CreateBlockDeviceNode | 透传 `E_TIMEOUT_MOUNT` | 是 |
| DestroyBlockDeviceNode | 透传 `E_TIMEOUT_MOUNT` | 否 |
| ReadPartitionTable | 透传（daemon 返回 `E_TIMEOUT_MOUNT` 或 `E_GET_PARTITION_TIMEOUT` 均按超时处理） | 是 |
| ReadMetadata | 透传 `E_TIMEOUT_MOUNT` | 是 |
| GetBlockInfoByType | 透传 `E_TIMEOUT_MOUNT`，出参清空 | 是（按 diskId） |
| Unmount | 透传 `E_TIMEOUT_MOUNT` | 否 |
| Check | 透传；`MountDiscoveredVolume` 挂载前检查失败或超时都不阻断挂载 | 否 |

### 端口归属：磁盘类型登记表

适配层维护进程内的登记表（`NoteDiskType`/`ForgetDiskType`），超时时按 diskId 或 devPath 查出磁盘类型，再由 `UsbHubCtl::GetPortByDiskType` 映射端口：

- **diskId → 类型**：`ResolveDiskTypeForEnv`（发现前）、`UpsertDiskAndPublishEvent` 登记；`DestroyALLDisk` 销毁节点成功后、`BuildAndSyncPartitions` 放弃盘时删除。
- **devPath 别名 → diskId**：`EnsureFsUuidReady`、`UpdateVolumeAfterFormat`、`MountVolumeByPath` 登记卷节点或 loop/mapper 路径，随 `ForgetDiskType` 一起删除，避免设备号复用后命中旧盘类型。
- **区间匹配**：未登记别名的 `vol-<maj>-<min>` 按同 major、minor 落在磁盘 minor 起 15 个号内归属到该盘（与分区 minor 分配一致）。
- 查不到类型或类型不在 hub 上（SD 卡、光驱等）时只返回超时码，不复位。

### UsbHubCtl 端口控制

| 项 | 规则 |
|----|------|
| 端口映射 | `DVR_USB` → DVR 口（1），`USB_FLAG` → 媒体口（0），其余类型不在 hub 上 |
| 复位动作 | usbd_cdc `ResetUsbPortPowerState`：下电、等 500ms、上电 |
| 配额 | 每个端口任意 4 小时内最多 10 次（复位与断电共用），超出只打日志忽略（`SetFault` 未实现） |
| 并发 | `hubCtlMutex_` 用 `try_to_lock`，已有端口控制在进行时直接跳过，不排队 |
| DFX | `ReportBehavior`：`UsbHubCtl::ResetPort`/`UsbHubCtl::PowerDown`（SUCCESS/FAIL），不计入故障统计 |

### statvfs 限时（已挂载盘不复位）

`GetFreeSizeOfVolume`/`GetTotalSizeOfVolume` 对 hub 上的盘经 `UsbHubCtl::RunWithIoTimeout` 限时 5s 执行 statvfs，超时返回 `E_STATVFS`，**不复位**（盘已挂载，断电会损坏正在写的文件系统）。worker 每端口上限 16 个（DVR 与媒体口分开计数）；达到上限时 `reset=false` 的调用不启动函数直接返回失败，`reset=true` 的调用在调用线程同步执行。

### usbd_cdc 客户端契约

`UsbdCdcClient` 不依赖 usbd_cdc innerkits，按 `OHOS.UsbdCdc.IUsbd` IDL 自行打包：SA 66724，`CheckSystemAbility` 取代理（不等 SA 加载，盘卡住时不再额外阻塞）；IPC code `12`（ResetUsbPortPowerState）/`13`（SetUsbPortPowerState）按 IDL 方法顺序硬编码；进程名 `disk_manager` 须在 usbd_cdc 白名单内，下电由谁持有就只能由同名进程上电；调用方需 `ohos.permission.MANAGE_USB_CONFIG`（`disk_manager.cfg`）。

## 死亡监听

`SdDeathRecipient` 实现 `IRemoteObject::DeathRecipient`，`OnRemoteDied` 重置 `storageDaemon_` proxy 为 nullptr。storage_daemon 崩溃后，下次调用 `EnsureProxyReady` 会重新 `GetSystemAbility(5004)`。`ResetSdProxy` 持锁移除并清空 `storageDaemon_` 与 `deathRecipient_`（幂等）；业务方法持锁内拷贝的副本在锁外 IPC，daemon 崩溃时副本调用返回 IPC 错误而非空指针崩溃。`DiskManagerClient::Connect` 同为三段式：`LoadSystemAbility` 等待（本地兜底上界 `SA_LOAD_WAIT_TIMEOUT_MS`，实际由 samgr 拉起回调时延决定：非穿戴默认 4s / 穿戴 12s，成功路径毫秒级）在锁外，不阻塞死亡回调与其他业务线程。

## 动态 so 扩展

| 适配器 | so 路径 | 接口 | 失败处理 |
|--------|---------|------|----------|
| `PcEncryptionAdapter` | `/system/lib64/libpc_encryption_ext_volume_user_api.z.so` | `QueryEncryptionStatus`、`NotifyVolumeMounted` | 返回 false（静默） |
| `UsbFuseAdapter` | `/system/lib64/libspace_ability_fuse_ext.z.so` | `NotifyUsbFuseMount`、`NotifyUsbFuseUmount`、`IsUsbFuseByType`、`IsUsbFuseEnabledForFsType` | 视为不支持（静默） |

通过 `Init`/`UnInit` 管理 `void *handler_`，`dlopen` 失败静默处理。不得在 handler 未就绪时调用 dlsym 符号。

## DFX 上报不含耗时字段

IpcDfxScope/RadarParameter/AuditLog 均无 duration 字段（详见 `service-and-dfx.md`）。当前只能靠 adapter enter/exit LOGI 日志时间戳人工对齐推断耗时。如需新增耗时打点，须在 adapter 调用前后埋点，不可侵入 `IpcDfxScope` 析构路径。

## 修改前检查

- 新增的操作是否需要经 storage_daemon 转发？是否属于重操作？
- adapter 方法是否保留了 enter/exit LOGI？
- 是否在串行 uevent 路径中插入了额外 IPC？
- 加密 U 盘流程改动是否保持在 `cryptVolMutex_` 内、PC_MANAGER 宏下？
- 动态 so 加载失败是否静默处理？
- 死亡监听是否正确重置 proxy？
- 车机：新增访问外卡的 daemon 调用是否需要限时？超时是否应复位端口（只限发现链路，已挂载盘的查询不复位）？新路径是否登记了磁盘类型？

## 测试指引

- adapter：`storage_daemon_adapter_test`、`storage_daemon_proxy_test`
- 车机超时与端口复位：`usb_hub_ctl_test`（UsbHubCtl/UsbdCdcClient）、`storage_daemon_adapter_test` 车机下编入的 `storage_daemon_adapter_cdc_test.cpp`（超时码透传、登记表、按端口复位）
- PC 加密：`pc_encryption_adapter_test`、`crypt_param_test`
- USB FUSE：`usb_fuse_adapter_test`
- Fuzz：`cryptparam_fuzzer`
- Mock：`mock_storage_daemon_adapter.h`、`storage_daemon_mock.h`
