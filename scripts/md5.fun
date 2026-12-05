// Run :fun md5 hello world to hash the string "hello world".
print({"irc9_say": "MD5 of " + env("FUN_ARGS") + ": " + openssl_md5(env("FUN_ARGS")) + ""})