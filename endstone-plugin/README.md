# Build the native companion

The initial target is Endstone **0.11.16** and Bedrock **26.65** on Windows x64. Use CMake 3.29 or newer, Ninja, a Visual Studio x64 C++ developer environment with the Windows SDK, and clang-cl with lld-link. The companion uses the official SDK’s `endstone_add_plugin` function. The Qt desktop build stays independent. [Endstone SDK build configuration](https://raw.githubusercontent.com/EndstoneMC/endstone/v0.11.16/CMakeLists.txt)

From an x64 developer PowerShell with LLVM and Ninja on its PATH, run:

```powershell
cd endstone-plugin
cmake --preset windows-clang
cmake --build --preset windows-clang-release
ctest --test-dir ../build/companion --output-on-failure
Get-FileHash ../build/companion/endstone_manager_bridge.dll -Algorithm SHA256
```

The output files are under `build/companion` in the repository root. The native test exercises real Windows pipe I/O, malformed handshake inputs, request authentication, reconnect and replay protection, and the bounded request queue. Windows CI also produces the DLL and its SHA-256.

Stop the target server and choose **Servers → More → Manage companion**. Select the DLL and supply the SHA-256 from the build or trusted artifact. Launch the same managed server from Endstone Manager after installation. Use the same menu to update or remove the DLL while the server is offline. **Settings → Companion settings** can disable future connections without removing installed files.

See the [protocol specification](PROTOCOL.md) for framing, peer authentication, the local trust boundary, and administrative request handling.
