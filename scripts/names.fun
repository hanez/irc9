// Run :fun names to list the users in the current channel.
#include <strings.fun>

fun comes_before(left, right)
  shared_length = min(len(left), len(right))
  for index in range(0, shared_length)
    if left[index] != right[index]
      return left[index] < right[index]
  return len(left) < len(right)

names = env("IRC9_NAMES")
users = []
if names != ""
  users = split(names, " ")
// Sort by nickname while keeping the status suffix on the displayed entry.
keys = []
for nick in users
  name_length = len(nick)
  if substr(nick, name_length - 1, 1) == "*"
    name_length = name_length - 1
  push(keys, string_to_bytes_ascii(str_to_lower(substr(nick, 0, name_length))))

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
