// Run :fun colors to preview Fun color markup in irc9.
// Syntax: <RRGGBB>text</RRGGBB> colors "text" and the closing tag resets.

print("<FF5555>Red</FF5555> <55FF55>Green</55FF55> <5555FF>Blue</5555FF>")
print("<FFAA00>Orange</FFAA00> <AA55FF>Purple</AA55FF> <00CCCC>Cyan</00CCCC>")
print("<FFFFFF>white</FFFFFF> <888888>gray</888888> <FFFF55>yellow</FFFF55>")

// Mix colored and plain text in one line.
name = env("IRC9_NICK")
if name == ""
  name = "you"
print("Hello, <00FF88>" + name + "</00FF88>! This is <FF66AA>Fun</FF66AA> color markup.")

// Closing tag resets to normal output color.
print("normal <FF0000>red</FF0000> normal again")
