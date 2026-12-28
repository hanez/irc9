// Run :fun sha256 hello world to hash the string "hello world".
// Compares the pure-Fun SHA-256 implementation with openssl_sha256().

// WARNING: The hahes do not match! sha256 seems to be broken in some way in Fun.

#include <crypt/sha256.fun>

text = env("FUN_ARGS")
sha = SHA256()
fun_hash = sha.sha256_str(text)
ssl = openssl_sha256(text)

print("SHA-256 of \"" + text + "\"")
print("  fun:     " + fun_hash)
print("  openssl: " + ssl)
if fun_hash == ssl
  print("  match: yes")
else
  print("  match: NO")

target = env("IRC9_TARGET")
if target != ""
  print({"irc9_say": "SHA-256(" + text + "): " + ssl + " [fun match: " + (fun_hash == ssl ? "yes" : "no") + "]"})
