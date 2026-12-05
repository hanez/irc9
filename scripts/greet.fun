// Run :fun greet Ada in a channel or query.
name = env("FUN_ARGS")
if name == ""
  name = "everyone"

target = env("IRC9_TARGET")
if target == ""
  print("Open a channel or query to send a greeting.")
else
  print({"irc9_say": "Hello, " + name + "! Greetings from " + env("IRC9_NICK") + "."})
