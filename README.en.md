# Grimorio Reference — Windows digital asset manager

[Download Windows x64](https://github.com/511wuyaoyao/grimorio-reference/releases/download/v0.1.31-r1/Grimorio-Reference-0.1.31-r1-windows-x64.exe) · [Release notes and SHA-256](https://github.com/511wuyaoyao/grimorio-reference/releases/latest) · [简体中文](README.md) · [License](LICENSE.md)

A desktop visual reference library for illustrators, animators, motion designers and video editors. The interface is primarily Chinese. This independent derivative of [Grimorio](https://github.com/Dohkku/grimorio) is distributed under AGPL-3.0-only.

![Source and index sidebars, image grid and color inspector](docs/showcase/library.png)

## Can I organize local video and online bookmarks together?

Yes. Reference existing folders or import a copy. Connect Bilibili or Douyin through the desktop login window. Drag items into a project index to combine sources without changing their original locations. Moving between bound favorites folders on the same service can update the real account. Online playback and sync depend on account permissions and website changes.

![Move a reference between two indexes](docs/showcase/index.gif)

The viewer supports playback ranges, black bar detection and custom covers. Bilibili official playback may create watch history. Direct playback does not submit watch history. This is not a video downloader.

## MCP server for local media organization

Install the Windows app and open the target library. Configure a trusted MCP client to run the actual path to `grimorio.exe` with these arguments over standard input/output. Replace the example library path.

```json
{"mcpServers":{"grimorio":{"command":"C:/Apps/Grimorio Reference/grimorio.exe","args":["--mcp","--lib","D:/Libraries/Demo.grimorio"]}}}
```

Start with `status`, `list_folders` and `search_items`. Search is metadata-based. Write tools preview changes by default. Check affected items and obtain permission before applying a write. Use `add_references` for thematic organization. See the [tool reference](app/mcp/README.md) and [privacy notes](PRIVACY.md).

## Installation and source

The unsigned installer targets Windows 10/11 x64. Verify the published checksum before running it. Online features require Microsoft Edge WebView2 Runtime. The optional background removal model is not bundled. Keep a separate test library if you also run upstream Grimorio. See [build instructions](docs/REFERENCE.md).
