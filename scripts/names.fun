// Run :fun names to list the users in the current channel.
// Use :fun names -c to keep the channel-tree nick colors in the output.
#include <strings.fun>

fun comes_before(left, right)
  shared_length = min(len(left), len(right))
  for index in range(0, shared_length)
    if left[index] != right[index]
      return left[index] < right[index]
  return len(left) < len(right)

fun name_key(nick)
  bytes = string_to_bytes_ascii(nick)
  start = 0
  // IRC9_NAMES -c prefixes nicks with: <color-control><digit><digit>
  // (mIRC color code). string_to_bytes_ascii() may represent the control
  // byte as 0, so accept both 0 and 3.
  if len(bytes) > 3 && (bytes[0] == 3 || bytes[0] == 0) && bytes[1] >= 48 && bytes[1] <= 57 && bytes[2] >= 48 && bytes[2] <= 57
    start = 3

  name_length = len(bytes)
  if name_length > start && bytes[name_length - 1] == 42
    name_length = name_length - 1

  name = ""
  i = start
  while i < name_length
    name = name + substr(nick, i, 1)
    i = i + 1
  return string_to_bytes_ascii(str_to_lower(name))

names = env("IRC9_NAMES")
users = []
if names != ""
  users = split(names, " ")

// Sort by nickname while keeping any color prefix and status suffix.
keys = []
for nick in users
  push(keys, name_key(nick))

for index in range(1, len(users))
  nick = users[index]
  key = keys[index]
  position = index
  while position > 0 && comes_before(key, keys[position - 1])
    users[position] = users[position - 1]
    keys[position] = keys[position - 1]
    position = position - 1
  users[position] = nick
  keys[position] = key

if len(users) > 0
  print(join(users, " "))
