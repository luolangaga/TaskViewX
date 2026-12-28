# TaskViewX 0.11 兼容性报告

## 标题栏最小化（开发版）

Build 26300，原生 Win32 测试窗口。跨进程 WM_NCHITTEST 在本机将部分最大化区域报告为最小化，实际点击收到 HTMAXBUTTON。改用 WM_GETTITLEBARINFOEX 的最小化按钮矩形。正常点击和短按均收到 SC_MINIMIZE，IsIconic 为真，两次均提交 16 次缩略图更新。正常点击时测试窗口纯色区下缘采样从 y=1087 经 1143、1241、1479 移至 1591，随后消失。移出按钮松开未最小化，点击最大化收到 SC_MAXIMIZE，两者均未触发动画。没有测量显示帧率或覆盖所有应用类型。

本机 DwmGetWindowAttribute 读取 DWMWA_TRANSITIONS_FORCEDISABLED 返回 E_INVALIDARG，跨进程设置和解除均返回 S_OK。读取失败时按默认开启过渡处理。仅在按钮按下且缩略图注册成功后修改单个窗口，最小化、取消、超时或正常退出时解除。不能保证异常退出时还原。可用 input-status.ps1 检查 MinimizeStarts、MinimizeCompleted、MinimizeFrames 和 MinimizeArmed。

## 本轮本机验证

### 桌面栏与选中描边

Windows 11 Build 26300，Release x64。桌面按 GUID 跟踪，按下和松开时核对目标，切换完成后再读 Shell 当前桌面。切换动画只展示起点和目标。桌面顺序变化或目标已失效时取消原点击。

DesktopClickTest overflow 在 6 个桌面的基础上创建 4 个临时桌面，滚动至末端后向宿主发送鼠标消息。依次选择 9、10、9、10，四次 Shell 当前 GUID 均与目标一致。预览槽宽 180 DIP，滚动绘制 20–21 次。删除末尾临时桌面及补位绘制 30 次，恢复了原列表和当前桌面。insert 新建绘制 33 次。测试没有稳定复现旧版误跳，无法排除其他竞态。没有用物理触控板复测横向滚动。

DesktopClickTest selection 检查 Win + Tab 与 Alt + Tab 的 WinUI 选框中间位置、终点覆盖、鼠标交接、重排和确认。MotionTest styles 检查 128 种布局组合。以上测试不包含逐像素图像比较或掉帧测量。

### 三指恢复窗口

在 Windows 11 Build 26300 上，`MotionTest pixels` 和 `MotionTest pixels-max` 使用两个重叠的纯色测试窗口。测试会短暂将光标移到测试窗口，确认命中后发送点击并恢复光标。确认前排窗口已获得焦点后，测试刻意反转缓存顺序，通过手势逻辑收起并恢复窗口。在重叠区域首次出现前排颜色后，普通、后排最大化两轮分别采到 43、46 个中心点样本，均未出现错色。两次前排各收到一次激活事件，后排均为零，窗口句柄与交换链指针保持一致。

颜色采样只在测试程序中使用。单点采样无法覆盖所有显示帧、其他区域、跨进程应用重绘或真实触控板操作。早期未确认测试窗口初始前台状态的试跑有错色，不能据此认定用户所见闪烁的原因。

- Windows 11 26300 上，来自另一进程的 Win + Tab、Alt + Tab 均显示 TaskViewX。UI Automation 直接切换 Explorer 的 TaskViewButton 时，检测到原生界面后成功转接一次。该路径需要可识别的原生标题和可用的任务栏按钮，无法保证原生界面零闪现。
- 贴靠组通过 [IsWindowArranged](https://learn.microsoft.com/en-us/windows/win32/winmsg/winuser/nf-winuser-iswindowarranged) 与同屏可见窗口的占用范围推断，不读取系统组 ID。两张实际半屏预览在两种概览中间隔均为 7 DIP。只有一个贴靠窗口时保留独立预览。最小化、分屏不完整、同屏多组重叠时可能无法识别。
- 测试进程用系统鼠标输入在自己的预览中选中普通和最小化测试窗口，两者均获得前台。仅向后台窗口投递点击消息时仍观察到前台请求失败。Shell 辅助激活只用于 26300 且核对窗口句柄和当前桌面，接口布局参考 [Windows 桌面接口定义](https://github.com/RadAd/DesktopsMenu/blob/master/Win10Desktops.h)。
- 本机没有实体触摸屏。系统报告 10 个触点，Raw Input 注册成功，120 秒收到 0 份触摸屏报告。全局指针重定向返回错误 5，参见 [Microsoft UIAccess 要求](https://learn.microsoft.com/en-us/windows/win32/api/winuser/nf-winuser-registerpointerinputtarget)。触摸屏跟手为独立开关，默认关闭，未实机验收。使用前需处理 [Windows 系统手势冲突](https://learn.microsoft.com/en-us/windows/win32/wintouch/detecting-and-tracking-multiple-touch-points)。
- 三指显示桌面和恢复窗口采用不透明末帧交接。跟手、一次滑动、取消、保留先前最小化窗口均完成测试，未通过逐帧录制验收零闪烁。

本机 Windows 11 Build 26300。使用 [DesktopClickTest selection](reports/selection10.txt) 回放 Win + Tab 和 Alt + Tab 的窗口过程，覆盖静止指针、鼠标重新接手、列表重排、重新枚举、确认目标、方向键与取消。测试检查提交的 HWND，不会关闭真实应用。这不能替代实体键盘在全部前台应用上的测试。历史报告里的桌面标识片段已替换为 A、B。

## 0.9 兼容性记录

Windows 11 x64 Build 26300。任务概览和 Alt + Tab 分别保存标题条样式、标题条位置、桌面栏样式和桌面栏位置。旧配置没有新字段时沿用原来的组合。选择隐藏后不显示对应控件。标题条关闭按钮只在实际绘制的区域内生效。

[布局回归](reports/styles09.txt)覆盖两种视图、四种标题样式、四种桌面栏样式和各两种位置的 128 种组合，检查位置、隐藏、标题命中区域、关闭按钮开关和桌面栏避让。关闭操作只检查命中矩形，未关闭用户的应用。检查了 WinUI 3 设置页的实际示意图。此轮未重新验证真实触控板长期操作。

首次启动通过 WinUI 3 ContentDialog 提供六步设置。第一步向常驻进程查询快捷键钩子和触控板接管状态，窗口存在但未返回状态时显示无法确认。这个状态表示接管已启动，无法据此保证每个应用或每次手势都能成功切换。

## 0.8 兼容性记录

Windows 11 x64 Build 26300。[输入回放](reports/input08.txt)覆盖三指变两指、四指变三指、停住、反向、补指及只提交一次。Raw Input 接收窗口和 HID 解析移到已有的输入钩子线程，界面线程按批处理时间戳和触点。Shell 不可用时仍检查接收窗口注册。

[跨桌面测试](reports/desktop08.txt)在真实桌面上回放四指横滑、掉指、松手和下一次三指上滑。测试进程主动移除自身 Raw Input 注册后检查恢复。用 WindowFromPoint 检查顶部和底部按钮，确认 WinUI 3 子窗口不再挡住点击。程序向概览投递快捷键对应的内部消息和鼠标消息，检查目标 GUID。顶部测试故意清空当前 Shell 管理接口，验证重新连接与一次补发。底部正常返回原桌面。任务栏任务视图按钮独立探针本轮不可用。

[松手激活](reports/held08.txt)、[任务栏退出](reports/taskbar08.txt)和[显示桌面及恢复](reports/return08.txt)使用临时测试窗口。上述回放不等于物理触控板长期操作。未捕获用户所述的十多秒故障现场，不能确认唯一根因。重试只在原桌面没有改变且没有更新的用户输入时进行。

## 0.7 兼容性记录

本机 Windows 11 x64 Build 26300。主进程通过 DesktopWindowXamlSource 承载 WinUI 3，使用 XAML Border、TextBlock 和平移动画。XAML 初始化失败时保留 DirectComposition 选框。DWM 实时预览及整屏位移仍由原生合成代码控制。

[桌面回归](reports/desktop07.txt)使用真实 Shell 桌面和程序内部手势回放。测试进程在切换后主动取消自己的 Raw Input 注册，检查重新注册和下一次概览是否可见。没有模拟物理触点，尚未验证真实触控板连续滑动的失效率。不能由注册成功推断每个 HID 报告都能送达。

[松手激活](reports/held07.txt)使用单独进程的最小化窗口。[任务栏回归](reports/taskbar07.txt)直接调用鼠标钩子并在测试中请求恢复目标窗口，检查点击是否放行及概览是否退出，不包含真实鼠标点击 Explorer 图标。早期回放出现过前台激活失败，仍需覆盖高权限、全屏和模态窗口。Windows 对[前台激活](https://learn.microsoft.com/en-us/windows/win32/api/winuser/nf-winuser-setforegroundwindow)有限制，[SwitchToThisWindow](https://learn.microsoft.com/en-us/windows/win32/api/winuser/nf-winuser-switchtothiswindow) 兼容路径也不保证可用。新输入到达后放弃重试，避免强行抢焦点。

[显示和恢复桌面](reports/return07.txt)在测试窗口验证两种模式及保留原来已最小化的窗口。

## 0.6 兼容性记录

本机 Windows 11 Build 26300。三指快速切换和四指小面板采用有回差的整格吸附，四指整屏模式仍按位移和速度切换。跨越两张预览时实机检查了独立 DirectComposition 前景层，描边连续可见。前景层创建失败时退回面板内描边，过渡中可能被缩略图遮挡。

[交互回放](reports/motion06.txt)验证阈值、列表端点、停留计时和工作区尺寸。[松手测试](reports/held06.txt)用独立进程创建最小化窗口，回放三指横滑及连续滚动，松手后验证目标窗口恢复到前台。[桌面测试](reports/desktop06.txt)检查了按钮实际命中和点击消息路由，四指小面板回放往返及桌面点击都通过真实桌面 ID 检查。切换确认改为单独读取当前 ID，最长等待 2.4 秒，超时写入 DesktopUnconfirmed 事件，避免模态弹窗干扰输入。旧版报错未稳定复现，未能确定唯一原因。

[显示桌面回放](reports/return06.txt)验证收起与还原。已调整末帧合成时序并留出任务栏，不能据此排除所有设备上的闪烁。悬停拦截仅在 UI Automation 能识别 TaskViewButton 且位置有效时生效。任务栏布局刚变化时存在刷新间隔。没有用物理触控板和鼠标完成全部回归，未覆盖管理员窗口、多屏和独占全屏。

## 0.5 历史记录

Build 26300，单机预览版。快速切换面板使用原生 DWM 缩略图和 DirectComposition，采用 Fluent 圆角、系统强调色和深浅主题。设置页为 WinUI 3。三指横滑和四指底栏默认按手指方向移动选框，整屏模式移动桌面内容。升级保留用户选择的外观、手势模式与三指反向设置。

[记忆测试](reports/recall05.txt)使用三个专用 HWND，两个可见，一个已最小化。验证了反向取消、下滑收起、再次上滑恢复两个窗口、第三个保持最小化以及下一次上滑打开概览。两种触发模式均通过。记忆只在当前进程内有效，按虚拟桌面 ID 区分。窗口在动画期间由 DWM 合成，在确认后执行真实的最小化或还原。动画背景使用桌面壁纸，桌面图标和任务栏的衔接可能可见。管理员、受保护、拒绝最小化的窗口及多显示器组合仍需单独验证。

[空桌面测试](reports/empty05.txt)清空测试程序中的本地候选，随后查询真实 Shell，展示其他桌面的窗口，再取消。未在该测试中实际切走或激活其他桌面的用户程序。[选框回放](reports/motion05.txt)检查了两个选框的连续位置、保留面板、方向键移动及取消。手势位移由测试程序驱动，未代替真人触控板验收。

## 0.4 历史记录

Windows 11 x64 Build 26300，预览版。新配置采用 Windows 卡片，升级保留已有外观和轨迹。托盘及快捷键启动仍需当前用户会话。三指和四指由独立消息窗口接收。丢弃四指收尾的残余触点后允许新手势恢复。[方向和缺失抬手测试](reports/check04.txt)通过。四指下滑在释放时调用 Shell MinimizeAll，未对用户全部窗口执行破坏当前工作布局的测试。

[桌面点击](reports/click04.txt)在本机向窗口过程发送按下和释放消息，顶部第 2 桌面和底部第 1 桌面均由系统 GUID 回读确认。[底部列表](reports/strip04.txt)列出了三个桌面。[整屏中点](reports/half04.txt)实测可见两边的窗口。整屏模式按实际桌面归属和窗口位置合成壁纸与 DWM 缩略图，松手后由系统切换。它无法保证桌面图标、任务栏、受保护窗口和系统动画无缝衔接。

[普通窗口](reports/focus04.txt)及[最小化窗口](reports/minimized04.txt)为另一个进程创建的测试窗体，最终两次独立测试均在恢复后复查了前台句柄。早期连测有焦点丢失，无法确认所有应用均已修复。新输入会中止重试。任务栏由 UI Automation 定位 TaskViewButton，实际控件中心交给低级鼠标回调，按下和释放均消费并投递了概览消息。此测试未使用真实鼠标，悬停、触屏和辅助功能调用不在覆盖范围。

[图标栏回放](reports/motion04b.txt)生成了 42 个图标位图，目视检查了图标栏。无图标窗口可能使用通用图标。收回时提前关闭模糊，隐藏后延迟释放缩略图。零点隐藏与反向可见通过逻辑检查，未逐显示帧排除闪烁。本次未用手指验证新版本跨应用连续滑动，也未验证管理员窗口、独占全屏、权限提示及多屏组合。尚未达到全部强制验收要求。

## 0.3 历史记录

本次更新覆盖两种视图的原位置缩放、从同侧边缘飞入、指针拖动重排、四指小型桌面预览和 WinUI 3 窗体。原位置缩放会重新读取屏幕上可见窗口的遮挡情况。用矩形区域估计遮挡，半透明和异形窗口存在误差。四指切换采用下方指示器，实际切换由 Windows 在松手后执行。没有实现对整个原生桌面的逐帧平移。

[0.3 渲染回归](reports/motion03.txt)在两种布局上各使用 38 个窗口，验证反向、暂停、拖动坐标、重排和四指撤回。该测试直接调用渲染逻辑，不是物理手指或鼠标输入。未用用户窗口测试实际跨桌面放置。设置页使用 WinUI 3 TitleBar、NavigationView、MicaBackdrop 和 Per-Monitor V2。已检查深浅主题。以下 0.2 数据作为基线保留。

## 0.2 基线

测试日期为本机时间 2026-12-26。此构建是预览版，尚未通过全部强制验收项。硬件为 Windows 11 x64 Build 26300、2880 × 1800、120 Hz、Intel Arc B390。系统同时枚举了虚拟显示适配器。仅有一台实测设备。

## 输入与异常恢复

- [设备探针](reports/probe.txt)读取到活动的精确式触摸板，支持 5 个触点。HID 报告长 30 字节，报告 ID 为 4，有 5 对 X/Y 和触点 ID。后台使用 RIDEV_INPUTSINK 注册 Usage Page 0x0D、Usage 0x05。没有滚轮转换。
- [后台计数](reports/input.txt)在用户实际操作的 120 秒窗口中收到 1,182 份报告，49 份为三指，45 份为四指。只记录计数。
- [首次接管](reports/trial.txt)中，三指和四指系统滑动缓存从 1、2 变到 0、0。期间收到 750 份报告，三指 210 帧、四指 0 帧。用户反馈画面出现晚或跟不上手指。退出后缓存恢复。第二次测试窗口用户未操作，[日志](reports/trial2.txt)为 0，不能作为改进后真机验证。
- [异常退出](reports/crash-recovery.txt)中，仅强制结束自建的测试主进程。守护进程退出前将缓存从 0、0 恢复到 1、2。测试前不存在的两个滑动注册表值也恢复为不存在。测试后按用户要求重新安装和持久运行，运行期间两项缓存为 0 属预期状态。未开启开机启动。
- [安装版组合键](reports/keys.txt)用 SendInput 向 Windows 提交两组按键，WH_KEYBOARD_LL 分别匹配并消费 Tab。监测的两个窗口类未记录出现。该测法无法排除单帧闪现、特殊输入桌面或其他 Shell 窗口类，不能证明全局独占。程序运行不需要 SendInput 来模拟切换，钩子会发出未分配的掩码键抑制菜单动作。
- [微软 Precision Touchpad 文档](https://learn.microsoft.com/en-us/windows/win32/input-precisiontouchpad/precision-touchpad-portal)将 TouchpadGesturesController 的使用范围限定在前台。后台 RAWINPUT 是观察通道。此版另借助[社区记录的设置缓存接口](https://stackoverflow.com/questions/73331905/disable-gestures-through-registry)通知 Shell，接口私有，不能保证升级后保持有效。并非已经证明 Windows 无法实现。未修改系统文件、驱动、安全设置或 Explorer 进程。

## 桌面、预览与界面

- [真实桌面测试](reports/probe.txt)成功取得 IVirtualDesktopManager、内部管理器、视图集合和固定服务。桌面数量 2 → 3 → 2。仅新建的测试桌面被重命名、删除。内部接口布局参照 [VirtualDesktop 24H2](https://github.com/MScholtes/VirtualDesktop/blob/master/VirtualDesktop11-24H2.cs)。适配层在 26100、26200、26300 尝试指定 IID，只有 26300 实测。其他版本停用内部管理器。接管触控板的设置写入仅允许 26300。
- 切换、重新排序、移动窗口、按窗口固定、按应用 ID 固定和设置壁纸有调用路径，未逐项实机验收。应用未提供 AppUserModelID 时应用固定会失败。桌面栏使用壁纸、真实窗口位置和 DWM 缩略图，隐藏桌面可能只显示壁纸。四指滑动仅预览桌面背景，松手后执行 Shell 切换，尚未实现完整桌面场景实时平移。概览显示期间定时检查状态，未实现完整事件双向同步。
- 两种样式均已运行。检查过真实窗口卡片、模糊、桌面缩略图和 WinUI 设置。缩略图基于 DWM，不逐帧截屏、不移动应用窗口。最小化、受保护、独占全屏及跨权限窗口可能空白或停留在最后一帧。概览集中于指针所在显示器，尚未独立管理所有显示器。
- 纯透明路径清空合成面到零 alpha，不绘制壁纸。实时模糊依赖非公开窗口属性。Acrylic 和 Mica 使用系统 backdrop，可能被系统策略降级。未完成模糊半径、亮度与进度的完整联动。窗口排序采用顶层 Z 序近似 MRU。中文输入法搜索、精确 MRU、黑名单、游戏模式、手势及快捷键全面重映射、分屏配置、交互式教学和自动修复均未完成。
- x64 Release 安装包在独立目录安装成功，启动 WinUI 设置后检测到“三指上下滑动”选项，卸载返回 0，测试目录和快捷方式移除。随后安装于当前用户 Programs 目录。此机预装 Windows App Runtime 1.8，干净系统的运行库安装还未验证。安装器未签名。原生 CMake 构建没有运行 .NET WinUI Analyzer。

## 连续四指切换回归（Windows 11 26300）

使用 Release 版 DesktopClickTest.exe rapid 回放触点帧，通过控制器实际消息处理和 Shell 切换已有三个虚拟桌面。测试结束恢复原桌面。旧版在首次松手后约 45 ms 再次滑动，第二次目标仍为桌面 2，实际也停在 2。

修改后，底部预览和整屏跟手分别测试 1 → 2 → 3 和反向。第二次输入覆盖动画尚在收尾、Shell 已接到请求但控制器未确认两种时序。8 组都到达预期桌面，随后三指上滑回放均打开可见且未被 DWM 隐藏的概览。注册丢失测试三次恢复耗时为 359、360、359 ms。外部切换未触发测试窗口的 Shell 隐藏标记，未验证隐藏后的实时迁移。回放未覆盖真实硬件长时间停报。

input-status.ps1 的 ReportAgeMs、MultiAgeMs、AxisAgeMs 记录最近一次触控板报告、至少三指报告和手势事件距今的毫秒数，尚无事件时为 0。ChainedSwipes 统计接续动画的次数，DesktopTimeouts 统计切换确认超时，LiveRealigns 统计可见期间迁移成功的窗口数。计数随进程重启清零。


## 当前版本覆盖说明

旧版的四指演示、延迟及连续切换结果仅供历史排查。已从主程序和设置页移除四指接管。启动只暂停系统三指滑动，旧版四指备份仅用于迁移恢复。Build 26300 本机从旧版切换后，系统缓存第 17 项为 0、第 18 项恢复为原值 2，恢复记录只有三指。四指尾部的三触点报告会被过滤。

WinUI 3 MenuFlyout 和 ContentDialog 在独立的 XAML 宿主中显示。系统材质随主题、透明效果及系统负载变化，纯透明、自选图片等配置仍优先。菜单中的分半布局为窗口定位，固定应用需要应用 ID。未通过真实分屏组的破坏性批量关闭、删除用户桌面来测试。

### 窗口激活和界面回归

DesktopClickTest click 对本程序测试窗口的卡片执行受保护的鼠标点击，并核对 GetForegroundWindow。普通窗口两次、最小化一次及快速切换回放一次通过。没有用户点击且测试进程未获得前台权限时，向窗口直接发送按下、抬起消息的测试仍可能失败。即使 Shell 返回 S_OK 也不能判定成功。修正了测试窗口把系统 WM_TIMER 误判为自身退出定时器的问题。

MotionTest styles 的 128 组位置、可见性和关闭热区组合通过。五种布局执行了滚动边界检查，窗口数量不足以溢出的布局只验证零滚动范围。右键菜单由 WinUI 3 渲染，测试宿主通过 UI Automation 调用“左侧贴靠”并收到正确命令 ID。未验证所有应用的贴靠响应。