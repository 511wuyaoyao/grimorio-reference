[English](LEEME.md) · [Español](LEEME.es.md) · 简体中文

# Grimorio 浏览器扩展

扩展可将图片、视频、网页和截图保存到本机 Grimorio 素材库。浏览器界面会根据浏览器语言自动选择简体中文。

- 在图片、视频或链接上右键，选择“保存到 Grimorio”。在网页空白处右键可保存完整网页。
- 在 Instagram、TikTok、X、4chan 和 Pinterest 上，素材上方也会显示保存按钮。
- 点击扩展图标可选择保存图片、完整网页或截图，并指定素材库文件夹。Alt+Shift+I 打开图片选择器，Alt+Shift+S 保存完整网页；快捷键可在浏览器的扩展设置中修改。

## 安装

1. 在 Grimorio 桌面程序的“设置 → 浏览器”中连接浏览器；也可以运行 grim navegador instalar。
2. 打开浏览器扩展管理页面，启用开发者模式，选择“加载已解压的扩展程序”，然后选择本目录 navegador。

扩展通过浏览器的原生消息机制与本机 Grimorio 通信。保存内容时若桌面程序未启动，扩展会尝试启动它。连接和格式细节见[英文说明](LEEME.md)。

## 测试

在本目录运行 npm ci，然后运行 npm test。中文语言包位于 _locales/zh_CN/messages.json，与英文和西班牙语语言包使用相同的消息键和占位符。