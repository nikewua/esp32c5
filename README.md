# Serial Tool

一个用 C 语言和 Win32 API 写的小型本地串口收发工具。

## 功能

- 枚举本机可见的 `COM1` 到 `COM256`
- 选择串口和波特率
- 打开/关闭串口
- 接收数据并显示到文本区
- 发送输入框内容，可勾选自动追加 `CRLF`

默认串口参数是 `8N1`：8 个数据位、无校验、1 个停止位。

## 编译

### 方法一：批处理

在 Visual Studio Developer Command Prompt、MinGW-w64 终端或已配置编译器 PATH 的 PowerShell 中运行：

```bat
build.bat
```

生成文件：

```text
build\serial_tool.exe
```

### 方法二：CMake

```bat
cmake -S . -B build
cmake --build build --config Release
```

## 使用

1. 插入 USB 串口设备。
2. 打开程序，选择对应 `COM` 口和波特率。
3. 点击 `Open`。
4. 下方输入框输入要发送的数据，点击 `Send`。
5. 接收数据会显示在中间的大文本框。

如果设备没有显示在列表里，确认驱动已安装，并在 Windows 设备管理器里查看实际串口号。
