# Colors

## TUI accent color

The interface accent (channel tree and divider) is set with
`-c RRGGBB`, `--color RRGGBB`, or `:color RRGGBB`. Any six-digit
hexadecimal RGB value is accepted — all 16,777,216 `RRGGBB` combinations
work, including any gray such as `808080`, `666666`, or `C0C0C0`. There is
no fixed 60-color or 216-color limit on the accent; the tables below cover
the named xterm palette entries and their 256-color fallbacks.

- On true-color terminals (`COLORS >= 0x1000000` — irc9 requests
  `alacritty-direct` or `xterm-direct` whenever `TERM` starts with `xterm`
  or contains `256color` or `-direct`), the exact `RRGGBB` value is used.
- On 256-color terminals, irc9 maps the requested RGB value to the nearest
  entry in the 216-color xterm 6x6x6 cube (xterm indices 16-231, with RGB
  levels `0`, `95`, `135`, `175`, `215`, `255`). The mapping is
  `16 + 36 * ((r + 25) / 51) + 6 * ((g + 25) / 51) + (b + 25) / 51`
  in `update_accent()` in `irc9.c`.
- On terminals with fewer than 256 colors, the accent is cyan.

### Neutral grays

The 256-color cube contains six neutral grays (`R=G=B`), so these exact
grays also work on 256-color terminals:

| Example | RRGGBB | xterm color | Name |
| --- | --- | --- | --- |
| <span style="color:#000000">████</span> | `000000` | 16 | Grey0 |
| <span style="color:#5F5F5F">████</span> | `5F5F5F` | 59 | Grey37 |
| <span style="color:#878787">████</span> | `878787` | 102 | Grey53 |
| <span style="color:#AFAFAF">████</span> | `AFAFAF` | 145 | Grey69 |
| <span style="color:#D7D7D7">████</span> | `D7D7D7` | 188 | Grey84 |
| <span style="color:#FFFFFF">████</span> | `FFFFFF` | 231 | Grey100 |

On true-color terminals, any other gray value works as well. For example,
these grays display exactly as written and snap to the listed cube color on
256-color terminals:

| Example | RRGGBB | Nearest 256-color fallback |
| --- | --- | --- |
| <span style="color:#202020">████</span> | `202020` | 59 `5F5F5F` Grey37 |
| <span style="color:#404040">████</span> | `404040` | 59 `5F5F5F` Grey37 |
| <span style="color:#666666">████</span> | `666666` | 102 `878787` Grey53 |
| <span style="color:#808080">████</span> | `808080` | 145 `AFAFAF` Grey69 |
| <span style="color:#999999">████</span> | `999999` | 145 `AFAFAF` Grey69 |
| <span style="color:#B0B0B0">████</span> | `B0B0B0` | 145 `AFAFAF` Grey69 |
| <span style="color:#C0C0C0">████</span> | `C0C0C0` | 188 `D7D7D7` Grey84 |
| <span style="color:#E0E0E0">████</span> | `E0E0E0` | 188 `D7D7D7` Grey84 |

### 256-color accent cube (216 colors)

Sorted by xterm color number. Some xterm names appear more than once; the
xterm color number identifies each entry uniquely.

| Example | RRGGBB | xterm color | Name |
| --- | --- | --- | --- |
| <span style="color:#000000">████</span> | `000000` | 16 | Grey0 |
| <span style="color:#00005F">████</span> | `00005F` | 17 | NavyBlue |
| <span style="color:#000087">████</span> | `000087` | 18 | DarkBlue |
| <span style="color:#0000AF">████</span> | `0000AF` | 19 | Blue3 |
| <span style="color:#0000D7">████</span> | `0000D7` | 20 | Blue3 |
| <span style="color:#0000FF">████</span> | `0000FF` | 21 | Blue1 |
| <span style="color:#005F00">████</span> | `005F00` | 22 | DarkGreen |
| <span style="color:#005F5F">████</span> | `005F5F` | 23 | DeepSkyBlue4 |
| <span style="color:#005F87">████</span> | `005F87` | 24 | DeepSkyBlue4 |
| <span style="color:#005FAF">████</span> | `005FAF` | 25 | DeepSkyBlue4 |
| <span style="color:#005FD7">████</span> | `005FD7` | 26 | DodgerBlue3 |
| <span style="color:#005FFF">████</span> | `005FFF` | 27 | DodgerBlue2 |
| <span style="color:#008700">████</span> | `008700` | 28 | Green4 |
| <span style="color:#00875F">████</span> | `00875F` | 29 | SpringGreen4 |
| <span style="color:#008787">████</span> | `008787` | 30 | Turquoise4 |
| <span style="color:#0087AF">████</span> | `0087AF` | 31 | DeepSkyBlue3 |
| <span style="color:#0087D7">████</span> | `0087D7` | 32 | DeepSkyBlue3 |
| <span style="color:#0087FF">████</span> | `0087FF` | 33 | DodgerBlue1 |
| <span style="color:#00AF00">████</span> | `00AF00` | 34 | Green3 |
| <span style="color:#00AF5F">████</span> | `00AF5F` | 35 | SpringGreen3 |
| <span style="color:#00AF87">████</span> | `00AF87` | 36 | DarkCyan |
| <span style="color:#00AFAF">████</span> | `00AFAF` | 37 | LightSeaGreen |
| <span style="color:#00AFD7">████</span> | `00AFD7` | 38 | DeepSkyBlue2 |
| <span style="color:#00AFFF">████</span> | `00AFFF` | 39 | DeepSkyBlue1 |
| <span style="color:#00D700">████</span> | `00D700` | 40 | Green3 |
| <span style="color:#00D75F">████</span> | `00D75F` | 41 | SpringGreen3 |
| <span style="color:#00D787">████</span> | `00D787` | 42 | SpringGreen2 |
| <span style="color:#00D7AF">████</span> | `00D7AF` | 43 | Cyan3 |
| <span style="color:#00D7D7">████</span> | `00D7D7` | 44 | DarkTurquoise |
| <span style="color:#00D7FF">████</span> | `00D7FF` | 45 | Turquoise2 |
| <span style="color:#00FF00">████</span> | `00FF00` | 46 | Green1 |
| <span style="color:#00FF5F">████</span> | `00FF5F` | 47 | SpringGreen2 |
| <span style="color:#00FF87">████</span> | `00FF87` | 48 | SpringGreen1 |
| <span style="color:#00FFAF">████</span> | `00FFAF` | 49 | MediumSpringGreen |
| <span style="color:#00FFD7">████</span> | `00FFD7` | 50 | Cyan2 |
| <span style="color:#00FFFF">████</span> | `00FFFF` | 51 | Cyan1 |
| <span style="color:#5F0000">████</span> | `5F0000` | 52 | DarkRed |
| <span style="color:#5F005F">████</span> | `5F005F` | 53 | DeepPink4 |
| <span style="color:#5F0087">████</span> | `5F0087` | 54 | Purple4 |
| <span style="color:#5F00AF">████</span> | `5F00AF` | 55 | Purple4 |
| <span style="color:#5F00D7">████</span> | `5F00D7` | 56 | Purple3 |
| <span style="color:#5F00FF">████</span> | `5F00FF` | 57 | BlueViolet |
| <span style="color:#5F5F00">████</span> | `5F5F00` | 58 | Orange4 |
| <span style="color:#5F5F5F">████</span> | `5F5F5F` | 59 | Grey37 |
| <span style="color:#5F5F87">████</span> | `5F5F87` | 60 | MediumPurple4 |
| <span style="color:#5F5FAF">████</span> | `5F5FAF` | 61 | SlateBlue3 |
| <span style="color:#5F5FD7">████</span> | `5F5FD7` | 62 | SlateBlue3 |
| <span style="color:#5F5FFF">████</span> | `5F5FFF` | 63 | RoyalBlue1 |
| <span style="color:#5F8700">████</span> | `5F8700` | 64 | Chartreuse4 |
| <span style="color:#5F875F">████</span> | `5F875F` | 65 | DarkSeaGreen4 |
| <span style="color:#5F8787">████</span> | `5F8787` | 66 | PaleTurquoise4 |
| <span style="color:#5F87AF">████</span> | `5F87AF` | 67 | SteelBlue |
| <span style="color:#5F87D7">████</span> | `5F87D7` | 68 | SteelBlue3 |
| <span style="color:#5F87FF">████</span> | `5F87FF` | 69 | CornflowerBlue |
| <span style="color:#5FAF00">████</span> | `5FAF00` | 70 | Chartreuse3 |
| <span style="color:#5FAF5F">████</span> | `5FAF5F` | 71 | DarkSeaGreen4 |
| <span style="color:#5FAF87">████</span> | `5FAF87` | 72 | CadetBlue |
| <span style="color:#5FAFAF">████</span> | `5FAFAF` | 73 | CadetBlue |
| <span style="color:#5FAFD7">████</span> | `5FAFD7` | 74 | SkyBlue3 |
| <span style="color:#5FAFFF">████</span> | `5FAFFF` | 75 | SteelBlue1 |
| <span style="color:#5FD700">████</span> | `5FD700` | 76 | Chartreuse3 |
| <span style="color:#5FD75F">████</span> | `5FD75F` | 77 | PaleGreen3 |
| <span style="color:#5FD787">████</span> | `5FD787` | 78 | SeaGreen3 |
| <span style="color:#5FD7AF">████</span> | `5FD7AF` | 79 | Aquamarine3 |
| <span style="color:#5FD7D7">████</span> | `5FD7D7` | 80 | MediumTurquoise |
| <span style="color:#5FD7FF">████</span> | `5FD7FF` | 81 | SteelBlue1 |
| <span style="color:#5FFF00">████</span> | `5FFF00` | 82 | Chartreuse2 |
| <span style="color:#5FFF5F">████</span> | `5FFF5F` | 83 | SeaGreen2 |
| <span style="color:#5FFF87">████</span> | `5FFF87` | 84 | SeaGreen1 |
| <span style="color:#5FFFAF">████</span> | `5FFFAF` | 85 | SeaGreen1 |
| <span style="color:#5FFFD7">████</span> | `5FFFD7` | 86 | Aquamarine1 |
| <span style="color:#5FFFFF">████</span> | `5FFFFF` | 87 | DarkSlateGray2 |
| <span style="color:#870000">████</span> | `870000` | 88 | DarkRed |
| <span style="color:#87005F">████</span> | `87005F` | 89 | DeepPink4 |
| <span style="color:#870087">████</span> | `870087` | 90 | DarkMagenta |
| <span style="color:#8700AF">████</span> | `8700AF` | 91 | DarkMagenta |
| <span style="color:#8700D7">████</span> | `8700D7` | 92 | DarkViolet |
| <span style="color:#8700FF">████</span> | `8700FF` | 93 | Purple |
| <span style="color:#875F00">████</span> | `875F00` | 94 | Orange4 |
| <span style="color:#875F5F">████</span> | `875F5F` | 95 | LightPink4 |
| <span style="color:#875F87">████</span> | `875F87` | 96 | Plum4 |
| <span style="color:#875FAF">████</span> | `875FAF` | 97 | MediumPurple3 |
| <span style="color:#875FD7">████</span> | `875FD7` | 98 | MediumPurple3 |
| <span style="color:#875FFF">████</span> | `875FFF` | 99 | SlateBlue1 |
| <span style="color:#878700">████</span> | `878700` | 100 | Yellow4 |
| <span style="color:#87875F">████</span> | `87875F` | 101 | Wheat4 |
| <span style="color:#878787">████</span> | `878787` | 102 | Grey53 |
| <span style="color:#8787AF">████</span> | `8787AF` | 103 | LightSlateGrey |
| <span style="color:#8787D7">████</span> | `8787D7` | 104 | MediumPurple |
| <span style="color:#8787FF">████</span> | `8787FF` | 105 | LightSlateBlue |
| <span style="color:#87AF00">████</span> | `87AF00` | 106 | Yellow4 |
| <span style="color:#87AF5F">████</span> | `87AF5F` | 107 | DarkOliveGreen3 |
| <span style="color:#87AF87">████</span> | `87AF87` | 108 | DarkSeaGreen |
| <span style="color:#87AFAF">████</span> | `87AFAF` | 109 | LightSkyBlue3 |
| <span style="color:#87AFD7">████</span> | `87AFD7` | 110 | LightSkyBlue3 |
| <span style="color:#87AFFF">████</span> | `87AFFF` | 111 | SkyBlue2 |
| <span style="color:#87D700">████</span> | `87D700` | 112 | Chartreuse2 |
| <span style="color:#87D75F">████</span> | `87D75F` | 113 | DarkOliveGreen3 |
| <span style="color:#87D787">████</span> | `87D787` | 114 | PaleGreen3 |
| <span style="color:#87D7AF">████</span> | `87D7AF` | 115 | DarkSeaGreen3 |
| <span style="color:#87D7D7">████</span> | `87D7D7` | 116 | DarkSlateGray3 |
| <span style="color:#87D7FF">████</span> | `87D7FF` | 117 | SkyBlue1 |
| <span style="color:#87FF00">████</span> | `87FF00` | 118 | Chartreuse1 |
| <span style="color:#87FF5F">████</span> | `87FF5F` | 119 | LightGreen |
| <span style="color:#87FF87">████</span> | `87FF87` | 120 | LightGreen |
| <span style="color:#87FFAF">████</span> | `87FFAF` | 121 | PaleGreen1 |
| <span style="color:#87FFD7">████</span> | `87FFD7` | 122 | Aquamarine1 |
| <span style="color:#87FFFF">████</span> | `87FFFF` | 123 | DarkSlateGray1 |
| <span style="color:#AF0000">████</span> | `AF0000` | 124 | Red3 |
| <span style="color:#AF005F">████</span> | `AF005F` | 125 | DeepPink4 |
| <span style="color:#AF0087">████</span> | `AF0087` | 126 | MediumVioletRed |
| <span style="color:#AF00AF">████</span> | `AF00AF` | 127 | Magenta3 |
| <span style="color:#AF00D7">████</span> | `AF00D7` | 128 | DarkViolet |
| <span style="color:#AF00FF">████</span> | `AF00FF` | 129 | Purple |
| <span style="color:#AF5F00">████</span> | `AF5F00` | 130 | DarkOrange3 |
| <span style="color:#AF5F5F">████</span> | `AF5F5F` | 131 | IndianRed |
| <span style="color:#AF5F87">████</span> | `AF5F87` | 132 | HotPink3 |
| <span style="color:#AF5FAF">████</span> | `AF5FAF` | 133 | MediumOrchid3 |
| <span style="color:#AF5FD7">████</span> | `AF5FD7` | 134 | MediumOrchid |
| <span style="color:#AF5FFF">████</span> | `AF5FFF` | 135 | MediumPurple2 |
| <span style="color:#AF8700">████</span> | `AF8700` | 136 | DarkGoldenrod |
| <span style="color:#AF875F">████</span> | `AF875F` | 137 | LightSalmon3 |
| <span style="color:#AF8787">████</span> | `AF8787` | 138 | RosyBrown |
| <span style="color:#AF87AF">████</span> | `AF87AF` | 139 | Grey63 |
| <span style="color:#AF87D7">████</span> | `AF87D7` | 140 | MediumPurple2 |
| <span style="color:#AF87FF">████</span> | `AF87FF` | 141 | MediumPurple1 |
| <span style="color:#AFAF00">████</span> | `AFAF00` | 142 | Gold3 |
| <span style="color:#AFAF5F">████</span> | `AFAF5F` | 143 | DarkKhaki |
| <span style="color:#AFAF87">████</span> | `AFAF87` | 144 | NavajoWhite3 |
| <span style="color:#AFAFAF">████</span> | `AFAFAF` | 145 | Grey69 |
| <span style="color:#AFAFD7">████</span> | `AFAFD7` | 146 | LightSteelBlue3 |
| <span style="color:#AFAFFF">████</span> | `AFAFFF` | 147 | LightSteelBlue |
| <span style="color:#AFD700">████</span> | `AFD700` | 148 | Yellow3 |
| <span style="color:#AFD75F">████</span> | `AFD75F` | 149 | DarkOliveGreen3 |
| <span style="color:#AFD787">████</span> | `AFD787` | 150 | DarkSeaGreen3 |
| <span style="color:#AFD7AF">████</span> | `AFD7AF` | 151 | DarkSeaGreen2 |
| <span style="color:#AFD7D7">████</span> | `AFD7D7` | 152 | LightCyan3 |
| <span style="color:#AFD7FF">████</span> | `AFD7FF` | 153 | LightSkyBlue1 |
| <span style="color:#AFFF00">████</span> | `AFFF00` | 154 | GreenYellow |
| <span style="color:#AFFF5F">████</span> | `AFFF5F` | 155 | DarkOliveGreen2 |
| <span style="color:#AFFF87">████</span> | `AFFF87` | 156 | PaleGreen1 |
| <span style="color:#AFFFAF">████</span> | `AFFFAF` | 157 | DarkSeaGreen2 |
| <span style="color:#AFFFD7">████</span> | `AFFFD7` | 158 | DarkSeaGreen1 |
| <span style="color:#AFFFFF">████</span> | `AFFFFF` | 159 | PaleTurquoise1 |
| <span style="color:#D70000">████</span> | `D70000` | 160 | Red3 |
| <span style="color:#D7005F">████</span> | `D7005F` | 161 | DeepPink3 |
| <span style="color:#D70087">████</span> | `D70087` | 162 | DeepPink3 |
| <span style="color:#D700AF">████</span> | `D700AF` | 163 | Magenta3 |
| <span style="color:#D700D7">████</span> | `D700D7` | 164 | Magenta3 |
| <span style="color:#D700FF">████</span> | `D700FF` | 165 | Magenta2 |
| <span style="color:#D75F00">████</span> | `D75F00` | 166 | DarkOrange3 |
| <span style="color:#D75F5F">████</span> | `D75F5F` | 167 | IndianRed |
| <span style="color:#D75F87">████</span> | `D75F87` | 168 | HotPink3 |
| <span style="color:#D75FAF">████</span> | `D75FAF` | 169 | HotPink2 |
| <span style="color:#D75FD7">████</span> | `D75FD7` | 170 | Orchid |
| <span style="color:#D75FFF">████</span> | `D75FFF` | 171 | MediumOrchid1 |
| <span style="color:#D78700">████</span> | `D78700` | 172 | Orange3 |
| <span style="color:#D7875F">████</span> | `D7875F` | 173 | LightSalmon3 |
| <span style="color:#D78787">████</span> | `D78787` | 174 | LightPink3 |
| <span style="color:#D787AF">████</span> | `D787AF` | 175 | Pink3 |
| <span style="color:#D787D7">████</span> | `D787D7` | 176 | Plum3 |
| <span style="color:#D787FF">████</span> | `D787FF` | 177 | Violet |
| <span style="color:#D7AF00">████</span> | `D7AF00` | 178 | Gold3 |
| <span style="color:#D7AF5F">████</span> | `D7AF5F` | 179 | LightGoldenrod3 |
| <span style="color:#D7AF87">████</span> | `D7AF87` | 180 | Tan |
| <span style="color:#D7AFAF">████</span> | `D7AFAF` | 181 | MistyRose3 |
| <span style="color:#D7AFD7">████</span> | `D7AFD7` | 182 | Thistle3 |
| <span style="color:#D7AFFF">████</span> | `D7AFFF` | 183 | Plum2 |
| <span style="color:#D7D700">████</span> | `D7D700` | 184 | Yellow3 |
| <span style="color:#D7D75F">████</span> | `D7D75F` | 185 | Khaki3 |
| <span style="color:#D7D787">████</span> | `D7D787` | 186 | LightGoldenrod2 |
| <span style="color:#D7D7AF">████</span> | `D7D7AF` | 187 | LightYellow3 |
| <span style="color:#D7D7D7">████</span> | `D7D7D7` | 188 | Grey84 |
| <span style="color:#D7D7FF">████</span> | `D7D7FF` | 189 | LightSteelBlue1 |
| <span style="color:#D7FF00">████</span> | `D7FF00` | 190 | Yellow2 |
| <span style="color:#D7FF5F">████</span> | `D7FF5F` | 191 | DarkOliveGreen1 |
| <span style="color:#D7FF87">████</span> | `D7FF87` | 192 | DarkOliveGreen1 |
| <span style="color:#D7FFAF">████</span> | `D7FFAF` | 193 | DarkSeaGreen1 |
| <span style="color:#D7FFD7">████</span> | `D7FFD7` | 194 | Honeydew2 |
| <span style="color:#D7FFFF">████</span> | `D7FFFF` | 195 | LightCyan1 |
| <span style="color:#FF0000">████</span> | `FF0000` | 196 | Red1 |
| <span style="color:#FF005F">████</span> | `FF005F` | 197 | DeepPink2 |
| <span style="color:#FF0087">████</span> | `FF0087` | 198 | DeepPink1 |
| <span style="color:#FF00AF">████</span> | `FF00AF` | 199 | DeepPink1 |
| <span style="color:#FF00D7">████</span> | `FF00D7` | 200 | Magenta2 |
| <span style="color:#FF00FF">████</span> | `FF00FF` | 201 | Magenta1 |
| <span style="color:#FF5F00">████</span> | `FF5F00` | 202 | OrangeRed1 |
| <span style="color:#FF5F5F">████</span> | `FF5F5F` | 203 | IndianRed1 |
| <span style="color:#FF5F87">████</span> | `FF5F87` | 204 | IndianRed1 |
| <span style="color:#FF5FAF">████</span> | `FF5FAF` | 205 | HotPink |
| <span style="color:#FF5FD7">████</span> | `FF5FD7` | 206 | HotPink |
| <span style="color:#FF5FFF">████</span> | `FF5FFF` | 207 | MediumOrchid1 |
| <span style="color:#FF8700">████</span> | `FF8700` | 208 | DarkOrange |
| <span style="color:#FF875F">████</span> | `FF875F` | 209 | Salmon1 |
| <span style="color:#FF8787">████</span> | `FF8787` | 210 | LightCoral |
| <span style="color:#FF87AF">████</span> | `FF87AF` | 211 | PaleVioletRed1 |
| <span style="color:#FF87D7">████</span> | `FF87D7` | 212 | Orchid2 |
| <span style="color:#FF87FF">████</span> | `FF87FF` | 213 | Orchid1 |
| <span style="color:#FFAF00">████</span> | `FFAF00` | 214 | Orange1 |
| <span style="color:#FFAF5F">████</span> | `FFAF5F` | 215 | SandyBrown |
| <span style="color:#FFAF87">████</span> | `FFAF87` | 216 | LightSalmon1 |
| <span style="color:#FFAFAF">████</span> | `FFAFAF` | 217 | LightPink1 |
| <span style="color:#FFAFD7">████</span> | `FFAFD7` | 218 | Pink1 |
| <span style="color:#FFAFFF">████</span> | `FFAFFF` | 219 | Plum1 |
| <span style="color:#FFD700">████</span> | `FFD700` | 220 | Gold1 |
| <span style="color:#FFD75F">████</span> | `FFD75F` | 221 | LightGoldenrod2 |
| <span style="color:#FFD787">████</span> | `FFD787` | 222 | LightGoldenrod2 |
| <span style="color:#FFD7AF">████</span> | `FFD7AF` | 223 | NavajoWhite1 |
| <span style="color:#FFD7D7">████</span> | `FFD7D7` | 224 | MistyRose1 |
| <span style="color:#FFD7FF">████</span> | `FFD7FF` | 225 | Thistle1 |
| <span style="color:#FFFF00">████</span> | `FFFF00` | 226 | Yellow1 |
| <span style="color:#FFFF5F">████</span> | `FFFF5F` | 227 | LightGoldenrod1 |
| <span style="color:#FFFF87">████</span> | `FFFF87` | 228 | Khaki1 |
| <span style="color:#FFFFAF">████</span> | `FFFFAF` | 229 | Wheat1 |
| <span style="color:#FFFFD7">████</span> | `FFFFD7` | 230 | Cornsilk1 |
| <span style="color:#FFFFFF">████</span> | `FFFFFF` | 231 | Grey100 |

## 60-color nick and channel palette

On 256-color terminals, irc9 colors nicknames and channel names in the tree
and chat panes from 60 chromatic entries of the cube above (the extended IRC
colors 28-87, mapped through `extended[]` in `irc_color()` in `irc9.c`).
This palette is a subset of the 216 accent colors; grays are not part of it.

Sorted by xterm color number.

| Example | RRGGBB | xterm color | Name |
| --- | --- | --- | --- |
| <span style="color:#000087">████</span> | `000087` | 18 | DarkBlue |
| <span style="color:#0000AF">████</span> | `0000AF` | 19 | Blue3 |
| <span style="color:#0000FF">████</span> | `0000FF` | 21 | Blue1 |
| <span style="color:#005FAF">████</span> | `005FAF` | 25 | DeepSkyBlue4 |
| <span style="color:#008700">████</span> | `008700` | 28 | Green4 |
| <span style="color:#008787">████</span> | `008787` | 30 | Turquoise4 |
| <span style="color:#0087AF">████</span> | `0087AF` | 31 | DeepSkyBlue3 |
| <span style="color:#00AF00">████</span> | `00AF00` | 34 | Green3 |
| <span style="color:#00AF5F">████</span> | `00AF5F` | 35 | SpringGreen3 |
| <span style="color:#00AF87">████</span> | `00AF87` | 36 | DarkCyan |
| <span style="color:#00D75F">████</span> | `00D75F` | 41 | SpringGreen3 |
| <span style="color:#00D7FF">████</span> | `00D7FF` | 45 | Turquoise2 |
| <span style="color:#00FF00">████</span> | `00FF00` | 46 | Green1 |
| <span style="color:#00FF87">████</span> | `00FF87` | 48 | SpringGreen1 |
| <span style="color:#00FFFF">████</span> | `00FFFF` | 51 | Cyan1 |
| <span style="color:#5F8700">████</span> | `5F8700` | 64 | Chartreuse4 |
| <span style="color:#5FAFFF">████</span> | `5FAFFF` | 75 | SteelBlue1 |
| <span style="color:#5FD7FF">████</span> | `5FD7FF` | 81 | SteelBlue1 |
| <span style="color:#5FFF5F">████</span> | `5FFF5F` | 83 | SeaGreen2 |
| <span style="color:#5FFFD7">████</span> | `5FFFD7` | 86 | Aquamarine1 |
| <span style="color:#5FFFFF">████</span> | `5FFFFF` | 87 | DarkSlateGray2 |
| <span style="color:#870000">████</span> | `870000` | 88 | DarkRed |
| <span style="color:#870087">████</span> | `870087` | 90 | DarkMagenta |
| <span style="color:#8700AF">████</span> | `8700AF` | 91 | DarkMagenta |
| <span style="color:#8700FF">████</span> | `8700FF` | 93 | Purple |
| <span style="color:#87AF00">████</span> | `87AF00` | 106 | Yellow4 |
| <span style="color:#87AFFF">████</span> | `87AFFF` | 111 | SkyBlue2 |
| <span style="color:#87D7FF">████</span> | `87D7FF` | 117 | SkyBlue1 |
| <span style="color:#87FFD7">████</span> | `87FFD7` | 122 | Aquamarine1 |
| <span style="color:#87FFFF">████</span> | `87FFFF` | 123 | DarkSlateGray1 |
| <span style="color:#AF0000">████</span> | `AF0000` | 124 | Red3 |
| <span style="color:#AF005F">████</span> | `AF005F` | 125 | DeepPink4 |
| <span style="color:#AF00AF">████</span> | `AF00AF` | 127 | Magenta3 |
| <span style="color:#AF00FF">████</span> | `AF00FF` | 129 | Purple |
| <span style="color:#AF5F00">████</span> | `AF5F00` | 130 | DarkOrange3 |
| <span style="color:#AFAF00">████</span> | `AFAF00` | 142 | Gold3 |
| <span style="color:#AFFF00">████</span> | `AFFF00` | 154 | GreenYellow |
| <span style="color:#AFFFAF">████</span> | `AFFFAF` | 157 | DarkSeaGreen2 |
| <span style="color:#D7005F">████</span> | `D7005F` | 161 | DeepPink3 |
| <span style="color:#D75F00">████</span> | `D75F00` | 166 | DarkOrange3 |
| <span style="color:#D75FFF">████</span> | `D75FFF` | 171 | MediumOrchid1 |
| <span style="color:#D7AFFF">████</span> | `D7AFFF` | 183 | Plum2 |
| <span style="color:#D7D700">████</span> | `D7D700` | 184 | Yellow3 |
| <span style="color:#D7FF5F">████</span> | `D7FF5F` | 191 | DarkOliveGreen1 |
| <span style="color:#D7FFAF">████</span> | `D7FFAF` | 193 | DarkSeaGreen1 |
| <span style="color:#FF0000">████</span> | `FF0000` | 196 | Red1 |
| <span style="color:#FF0087">████</span> | `FF0087` | 198 | DeepPink1 |
| <span style="color:#FF00FF">████</span> | `FF00FF` | 201 | Magenta1 |
| <span style="color:#FF5F5F">████</span> | `FF5F5F` | 203 | IndianRed1 |
| <span style="color:#FF5FAF">████</span> | `FF5FAF` | 205 | HotPink |
| <span style="color:#FF5FFF">████</span> | `FF5FFF` | 207 | MediumOrchid1 |
| <span style="color:#FF8700">████</span> | `FF8700` | 208 | DarkOrange |
| <span style="color:#FF87D7">████</span> | `FF87D7` | 212 | Orchid2 |
| <span style="color:#FFAF5F">████</span> | `FFAF5F` | 215 | SandyBrown |
| <span style="color:#FFAFAF">████</span> | `FFAFAF` | 217 | LightPink1 |
| <span style="color:#FFAFFF">████</span> | `FFAFFF` | 219 | Plum1 |
| <span style="color:#FFD7AF">████</span> | `FFD7AF` | 223 | NavajoWhite1 |
| <span style="color:#FFFF00">████</span> | `FFFF00` | 226 | Yellow1 |
| <span style="color:#FFFF5F">████</span> | `FFFF5F` | 227 | LightGoldenrod1 |
| <span style="color:#FFFFAF">████</span> | `FFFFAF` | 229 | Wheat1 |

Color names follow the [256 colors cheat sheet](https://www.ditig.com/256-colors-cheat-sheet)
by Jonas Jared Jacek, licensed under [CC BY-NC-SA 4.0](https://creativecommons.org/licenses/by-nc-sa/4.0/).
