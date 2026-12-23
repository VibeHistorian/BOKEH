# BOKEH

### Multi-effect spectral processor plugin with a visual display.

Draw around sounds in a mix and apply one of 25 spectral effects inside or outside the selection.

| Control | Explanation |
| --- | --- |
| Quick Target | Predefined useful starting areas |
| Analysis | How sounds should be separated |
| Rectangle / Lasso | Selection tool choice (Alt/Ctrl/Shift modifies behavior) |
| Inside / Outside | Whether the effect applies to the drawn area or the outside |
| Character | Selected effect |
| Profile | How the effect is applied across the area |
| Intensity | Effect strength |
| Focus / Effect levels | Volume control for each area |
| Dry/Wet | % blend with original audio |
| Output | Final gain|
| BOKEH logo | Switch to advanced mode (e.g. renamed effect groups) |
| Gain toggle | Whether gain compensation is turned on for supported effects (marked *) |

Build with CMake 3.22+ and a C++17 compiler. CMake fetches JUCE. Mac builds require macOS 26+ and Xcode 26+.

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release --parallel
```
