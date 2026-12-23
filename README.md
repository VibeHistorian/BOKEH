# BOKEH v0.8.2 [beta]

### Multi-effect spectral processor plugin with a visual display.

Draw shapes and use any of 25 spectral effects inside or outside the selection.

<img width="1144" height="780" alt="image" src="https://github.com/user-attachments/assets/d49ca830-0f08-4642-9b0e-f330ee828a7f" />

| Group | Effects |
| --- | --- |
| Blur | Optical<br>Myopia |
| Reverb | Motion\*<br>Dream\*<br>Bloom\* |
| Delay | Afterimage\*<br>Kaleidoscope |
| Modulation | Double Vision<br>Chromatic Aberration<br>Floaters\*<br>Strobe |
| Distortion | Bloodshot\*<br>Cataracts\*<br>Glare\* |
| Pitch | Tunnel Vision<br>Prism<br>Ultraviolet\*<br>Diffraction\*<br>Caustics |
| Filter | Fisheye\*<br>Blind Spot |
| Dynamics & Texture | Night Vision\*<br>Underexposure<br>Negative\*<br>Visual Snow\* |

\* Supports gain compensation.

**UI Controls**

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
| Resolution | Quality and speed of analysis/processing (affects latency/DAW delay compensation) |
| BOKEH logo | Switch to advanced mode (e.g. renamed effect groups) |
| Gain toggle | Whether gain compensation is turned on for supported effects (marked *) |

**Build**

Build with CMake 3.22+ and a C++17 compiler. CMake fetches JUCE. Mac builds require macOS 26+ and Xcode 26+.

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release --parallel
```

**License**: MIT

**AI disclosure**: almost entirely coded by AI, with human testing and verification afterwards
