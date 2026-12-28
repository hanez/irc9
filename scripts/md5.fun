// Run :fun md5 hello world to hash the string "hello world".
// Compares the legacy pure-Fun MD5 implementation with openssl_md5().

#include <crypt/md5_legacy.fun>

fun md5_legacy_str(s)
  bytes = string_to_bytes_ascii(s)
  digest = md5_bytes(bytes)
  return bytes_to_hex(digest)

text = env("FUN_ARGS")
legacy = md5_legacy_str(text)
ssl = openssl_md5(text)

print("MD5 of \"" + text + "\"")
print("  legacy:  " + legacy)
print("  openssl: " + ssl)
if legacy == ssl
  print("  match: yes")
else
  print("  match: NO")

target = env("IRC9_TARGET")
if target != ""
  print({"irc9_say": "MD5(" + text + "): " + ssl + " [legacy match: " + (legacy == ssl ? "yes" : "no") + "]"})
