// Run :fun sha512 hello world to hash the string "hello world".
// Compares the pure-Fun SHA-512 implementation with openssl_sha512().

#include <crypt/sha512.fun>

text = env("FUN_ARGS")
sha = SHA512()
fun_hash = sha.sha512_str(text)
ssl = openssl_sha512(text)

print("SHA-512 of \"" + text + "\"")
print("  fun:     " + fun_hash)
print("  openssl: " + ssl)
if fun_hash == ssl
  print("  match: yes")
else
  print("  match: NO")

target = env("IRC9_TARGET")
if target != ""
  print({"irc9_say": "SHA-512(" + text + "): " + ssl + " [fun match: " + (fun_hash == ssl ? "yes" : "no") + "]"})
