# Native-only reduction candidate

Removed Godot presentation and its native adapter, Godot asset preparation and CI job, historical images/videos and generated evidence. All removed files are preserved byte-for-byte in DATA-removed-material.zip. Original archive remains the rollback source for edited files. Retained all gameplay, desktop renderer, runtime assets, native tests and Markdown specifications. Historical documentation links may refer to archived files. Asset root is resolved before GLFW initialization; this change is not yet verified on macOS. No authored-asset fallback deletion or runtime asset recompression attempted.

Validation: six independently compiled C++17 tests passed (enemy locomotion, enemy embodiment, phone menu layout, menu navigation, material response, scene lighting response). CMake test registrations unchanged. Full native build and Mac runtime not verified.

macOS fresh build:

```sh
cmake -S . -B build/mac-release -DCMAKE_BUILD_TYPE=Release -DDB_ENABLE_DEVELOPER_CONSOLE=ON
cmake --build build/mac-release --parallel 8
ctest --test-dir build/mac-release --output-on-failure
```
