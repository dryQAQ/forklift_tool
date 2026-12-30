# ANT 配置编辑器

独立的 Windows 工程师调试工具。支持按分类查看、搜索和维护 `bus.yaml` 与 `ant_ui.json`，包括嵌套对象和列表。保存时在原文件目录生成时间戳备份，再替换所选原文件。

## 使用

1. 启动本机 `ant_ui.exe`，再启动车体上的 `windows_bus_gateway` 或兼容的 `forklift_bus_gateway`。
2. 双击 `dist/AntConfigEditor.exe`。填写车体 IP 和网关端口（默认 `9100`），点「检查并连接」。界面确认本机进程存在、且网关回应 ANT 协议握手后，开放配置文件。
3. 选择左侧「车体」或「上位机」，从「打开配置」选取文件。

   - **车体 `bus.yaml`** 可用车体 SFTP 浏览。填写车体 SSH 用户名、端口（默认 `22`），使用密码、私钥或 SSH 代理认证。首次遇到系统已知主机文件中没有的密钥时，界面会显示指纹，供工程师核对。默认探查 `~/.config/windows_bus_gateway` 和 `~/.config/forklift_nav_deploy`，也可以直接输入车体上实际使用的绝对路径。若已通过共享目录挂载车体文件，也可在「打开配置」中选择对应路径。
   - **上位机 `ant_ui.json`** 使用本地文件选择器。优先定位到运行进程用 `--config` 指定的文件，其次使用程序目录、进程工作目录或用户配置目录。请确认顶部显示的位置是想修改的文件。

4. 用左侧分类缩小范围，或按字段、路径、值和备注搜索。「类型」后的「字段备注」显示配置原注释，双击备注可查看全文。双击字段或值编辑。「新增」可添加到根目录、选中项同级或选中的对象/数组。「删除」会移除选中项及其子项。
5. 点「保存到原文件」，或按 `Ctrl+S`。界面底部会显示备份路径。若原文件在打开后又被其他程序写入，编辑器会保留当前修改并提示重新读取。配置生效时间由各程序决定，通常需重启对应程序。

SFTP 保存需要账户对配置目录有读取、创建文件和替换权限，且服务器支持 OpenSSH 的原子替换扩展。程序运行中会定期复查网关和上位机状态。若其中一个停止，当前内存中的修改会保留，待恢复后可继续编辑和保存。

## 源码运行和构建

在本目录使用 Windows x64 的 Python 3.12（含 Tk）。

```powershell
python -m venv .venv
.\.venv\Scripts\python.exe -m pip install -r requirements.txt
.\.venv\Scripts\python.exe app.py
```

构建可独立运行的 Windows 可执行文件。

```powershell
.\.venv\Scripts\python.exe -m pip install "pyinstaller>=6.12,<7"
.\.venv\Scripts\python.exe -m PyInstaller --noconfirm AntConfigEditor.spec
```
