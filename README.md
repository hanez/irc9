# irc9

![irc9](irc9.png)

A deliberately minimal console IRC client in C. No network list, no settings
commands, no plugins. Just servers, windows, timestamps, and two keys to move
around + some more keys you can use.

## Build and run

```sh
make
./irc9                 # finds a config automatically (see below)
./irc9 myconfig.conf   # or point at a config explicitly
./irc9 -s myconfig.conf # hide channel activity notices
```

`-v` and `--version` print the program version. `-h` and `--help` print the
version and command-line usage.

`-s` and `--silent` hide channel join, quit, leave, and sync notices, as well as
nickname-change and mode-change notices.
`-C` and `--colored` color nicknames in channel and private chats and in
nicklists. Your own nick is always green in this mode, including in the status
line. Channel names in the tree keep their assigned color after the first
incoming message. On xterm and terminals that advertise 256-color support,
irc9 assigns colors from a 60-color palette.
Use `-c RRGGBB` or `--color RRGGBB` to replace the default cyan accent on
the channel tree and divider. For example, `./irc9 --color FF8800` uses
orange on terminals with true-color support.
Use `--scrollback LINES` to set how many lines each window retains. The default
is 500 lines. For example, `./irc9 --scrollback 2000` keeps 2000 lines per window.
Use `--history` to save submitted slash and colon commands to `~/.irc9/history` and
recall the 256 most recent commands with Up and Down across sessions.
Use `--log N` to keep the latest N scrollback lines per channel or private chat
in `~/.irc9/cache/CONVERSATION`. Cache filenames include the conversation name
and a server-specific suffix. Run irc9 with `--log N` again to restore the
cached lines when you rejoin a channel or reopen a private chat. The window
displays up to its configured scrollback limit.

With no config path, irc9 reads `~/.irc9/config`. Pass a config file path
on the command line to use a different file. When irc9 uses the default config
path, it moves an existing `~/.irc9rc` to `~/.irc9/config` if the destination
is absent. When history is enabled, it similarly moves `~/.irc9_history` to
`~/.irc9/history` if the destination is absent.

Connection attempts (DNS, connect and TLS handshake) run in the background, so
the interface opens and stays usable even when the network is down or DNS is
slow; failed servers retry automatically.

Requires a C compiler, wide-character ncurses development files (ncursesw), and an ANSI-compatible terminal with an alternate screen.
TLS is compiled in automatically when OpenSSL development files are available (`pkg-config --exists openssl`); no
special flags are needed. Without OpenSSL the client still builds, but server
lines marked `ssl`/`tls` cannot connect.

## Configuration

One file, ten active keywords:

```
nick irc9user
user irc9user
real Happy irc9 User
# strip_formatting off  # default on; off renders IRC bold/color/etc.

# Libera and OFTC use TLS on 6697. Use port 6667 without the ssl keyword for
# plain TCP. The optional sasl line applies to the server above it; the SASL
# user is your account name. An optional autocommand runs after registration on
# the server above it, before startup channel joins. Separate slash commands with
# commas. irc9 waits two seconds between commands.

# libera
server irc.libera.chat 6697 ssl
name Libera Chat
# Suppress incoming messages from these nicknames on this server.
# blacklist user1,user2,user3
# sasl irc9user my-sasl-password
# autocommand /query user1,/query user2
# Uncomment channel lines to join at startup.
# Each channel line applies to the server above it.
# Optional comma-separated slash commands run after the channel join succeeds.
# irc9 waits two seconds between commands on the same line.
# channel #channel /msg ChanServ OP #channel nickname,/mode #channel
channel #irc9
# channel #murx
# channel #zynk
# sticky #irc9,user1,user2

# oftc
# server irc.oftc.net 6697 ssl
# name OFTC
# sasl irc9user my-sasl-password
# autocommand PRIVMSG NickServ :STATUS irc9user
# channel #linux
```

`nick`, `user`, and `real` are global. A `server` line starts a new server:

```
server <host> [port] [ssl|tls]
```

An optional `name <display name>` line below `server` sets its label in the
channel tree. The label defaults to the hostname.

Add `blacklist user1,user2,user3` below a `server` line to suppress incoming
channel messages, private messages, and notices from those nicknames on that
server. Matching is case-insensitive. You can add multiple blacklist lines
for the same server.

The port defaults to `6667`. The optional third token `ssl` or `tls` enables
TLS; use port `6697` for Libera and OFTC. A `sasl <user> <pass>` line applies to
the most recent `server` line and enables SASL PLAIN for that server only. The
SASL user is your account name (for many people this is the same as the nick).

Use `alias NAME COMMAND [ARGS]` to define a global shortcut for commands typed
at the input prompt. Either prefix can map to either command type. For example,
`alias :w /whois` makes `:w alice` run `/whois alice`, and `alias /f :fun`
runs `:fun` with any arguments you type. Aliases expand once, and the last
definition of a name wins.

Place an optional `autocommand` below the corresponding `server` line,
immediately after its `sasl` line when present. For example,
`autocommand /query user1,/query user2` opens two query windows, two seconds apart.
A comma followed by a slash command or `:fun`, with optional spaces or tabs between them, starts
the next command. The first command can also use raw IRC syntax, as in
`autocommand PRIVMSG NickServ :STATUS mynick`. Use `/raw` for later raw commands.
The sequence runs once per successful registration, including reconnects, after
SASL negotiation when configured and before startup channel joins.

To join channels automatically at startup, add one
`channel #name` line per channel below the corresponding `server` line.
After registration, irc9 sends one startup JOIN every two seconds per server.
Add comma-separated slash commands after the channel name, for example
`channel #channel /msg ChanServ OP #channel nickname,/mode #channel`.
The first command runs when the server confirms the join. irc9 waits two seconds
between commands on the same line and runs them in the joined channel's context.
A comma followed by a slash command or `:fun`, with optional spaces or tabs between them, starts the next command.
Blank lines and whole-line comments starting with `#` are ignored.

TLS certificates are verified against a system CA bundle when one is found.
If no usable bundle is available, verification is disabled rather than
blocking the connection.

Create `~/.irc9` and copy `config-example` to `~/.irc9/config` as a starting point.

## Tools

### Convert an Irssi configuration

Run [`irssi2irc9`](irssi2irc9) with Python 3 to convert an Irssi config.
The tool writes the irc9 config to stdout and diagnostics to stderr.
It reads `~/.irssi/config` by default. Pass a path to convert a different file.

```sh
./irssi2irc9
./irssi2irc9 /path/to/irssi/config
```

To save the default conversion directly to the irc9 config file, run

```sh
./irssi2irc9 -s > ~/.irc9/config
```

Pass `-s` or `--silent` to suppress conversion warnings and the generated
header comment. Errors still appear on stderr.

The converter carries over IRC servers, ports, direct TLS, user identities,
SASL PLAIN credentials, and autojoin channels. It translates supported network
and server `autosendcmd` commands into irc9 `autocommand` entries. Supported
channel commands run after joining unkeyed channels.

Review the converted file before running `./irc9 irc9.conf`. irc9 connects to
every listed server, including entries that Irssi used as fallbacks. Irssi
aliases, window layouts, STARTTLS, and server registration passwords have no
direct equivalent in the generated config.

## Fun scripts

More about Fun: [https://xw3.org/fun/fun](https://xw3.org/fun/fun), have Fun!

### Build and run

Build irc9 with `make -B WITH_FUN=1` to enable scripting. The build uses the
installed Fun headers and `libfun_core`. Set `FUN_CPPFLAGS` and `FUN_LDLIBS`
if Fun is installed in a nonstandard location. A plain `make` builds without Fun.

irc9 looks for scripts in `~/.irc9/scripts/` by default. To run the bundled
scripts from the repository root, start irc9 with `./irc9 --scripts ./scripts`.
Run a script with `:fun <script> [args]`. The `.fun` extension is optional.

- `:fun greet Ada` sends a greeting from a channel or query. [greet.fun](scripts/greet.fun)
- `:fun names` displays the current channel's nicknames alphabetically on one line, with status asterisks where applicable. [names.fun](scripts/names.fun)

### Script environment

Each script runs synchronously in a fresh Fun VM with the same permissions as
irc9. Use `env("VARIABLE")` to read the values irc9 supplies for that invocation.

| Variable | Value |
| --- | --- |
| `FUN_ARGS` | Remaining command text after the script name, with leading spaces and tabs removed. Empty when no arguments are supplied. |
| `IRC9_NICK` | Your current nickname on the invoking window's server. |
| `IRC9_SERVER` | Hostname of the invoking window's server. |
| `IRC9_TARGET` | Channel or query name. Empty in a server window. |
| `IRC9_NAMES` | Space-separated nicknames from the current channel's locally tracked member list, in `/names` order. Members with a tracked prefix status have a trailing `*`. Empty outside a channel or when the member list is empty. |

### Output

Values emitted by `print()` or `echo()` appear in the invoking window. To send
a message to the current channel or query, emit
`print({"irc9_say": "Hello!"})`. irc9 sends messages from successful script
runs through its normal chat handling.

## Layout

```
 [irc9] irc.example / #general
┌──────────────────────┐┌───────────────────────────────────────┐
│*irc.example          ││ General discussion                    │
| |-#general           |├───────────────────────────────────────┤
│ |-#help(3)           ││                                       │
│ \-alice              ││ [10:21] <alice> hello there           │
│*irc.other            ││ [10:22] <bob> hi                      │
│                      ││ [10:22] * alice!u@host joined #help   │
└──────────────────────┘└───────────────────────────────────────┘
 [10:23] (me@irc.example:6697 [TLS])
> your message here
```

The left column is a tree: each server and its windows (channels and private
message windows). Channels appear before private message windows, with
uppercase names sorting before lowercase names in each group. An unread window
shows `(n)` next to its name. Each server shows its total unread count after
its name, including when folded. The server count appears after startup channel
joins finish. A spinner follows the server name and any unread count while
irc9 runs startup commands, opens queries, or waits for channel joins.
Unread counts include chat messages, actions, and chat notices.
`*` marks an unfolded, connected server. `+` marks a folded server. The selected server or window is shown bold and underlined. Highlights use the
terminal's default background so transparency is preserved where supported.
Channel topics wrap to the chat pane width and stay at the top while you scroll.
On short terminals, the topic leaves room for at least one chat line when possible.
The right pane shows the current window's scrollback with `[HH:MM]` timestamps.
Joins, parts and quits include the full hostmask; joins and parts also name the
channel. The status line above the input shows the time, nick, server, port, TLS state, and user modes.
Joining a channel prints its nicklist. `/n` and `/names` print it again.
Channel privileges such as operator or voice appear as a trailing `*` (for example, `alice*`).
CTCP `ACTION`, `VERSION`, `PING`, `TIME`, and `USERINFO` are understood; KICK,
MODE, TOPIC, and INVITE events are shown in the relevant window.

## Screenshot

![screenshot](screenshot.png)

## Keys

| Key | Action |
| --- | --- |
| `Tab` | complete a `/` command or a nick; press again to cycle matches (recently completed nicks come first) |
| `Ctrl+Left` / `Ctrl+Right` | move to the previous / next word in the input line |
| `Ctrl+PgUp` / `Ctrl+PgDn` | scroll the channel tree by one row |
| `Ctrl+Y` | hide or show the channel tree and channel topic |
| `Ctrl+N` or `Ctrl+Down` / `Ctrl+P` or `Ctrl+Up` | next / previous visible window (tree order, wraps around) |
| Enter | with empty input, fold or unfold a server, or toggle a chat’s sticky status (`*` after its name) |
| `Ctrl+O` | toggle hiding inactive channels and private chats with no unread messages. Active and sticky chats stay visible when their server is unfolded |
| `PageUp` / `PageDown` | scroll the current window |
| `ctrl-l` | clear the screen (history stays scrollable) |
| `ctrl-t` | toggle copy view, which hides the tree, chat timestamps, and sender names |
| `ctrl-s` | save the current window’s scrollback to a new plain-text file |
| Up / Down | browse slash and colon command history with `--history` |
| Left / Right, Home / End | edit the input line |
| `Del` | delete the character at the cursor |

At the save prompt, type a path and press Enter, or press Esc or Ctrl-G to
cancel. Existing files are protected from overwrites.


## Runtime options

Type a command starting with `:` in the input line to use a command-line
option inside irc9. Settings apply to the current session. Only the command names below are
reserved. Other colon-prefixed text is sent as a chat message.

| Command | Action |
| --- | --- |
| `:colored` / `:nocolored` | Enable or disable nickname coloring for new lines and tree entries |
| `:silent` / `:nosilent` | Hide or show future channel activity notices |
| `:color RRGGBB` / `:nocolor` | Set the interface accent or restore the default cyan |
| `:scrollback LINES` / `:noscrollback` | Resize scrollback in every window or restore the 500-line default. Reducing the limit discards the oldest lines |
| `:history` / `:nohistory` | Enable or disable saving and browsing slash and colon command history |
| `:version` | Show the program version in the current window |
| `:help` | List the runtime options in the current window |

## Commands

There is no command for changing settings — edit the config file and restart
instead.

| Command | Action |
| --- | --- |
| `/join #chan` | join a channel |
| `/n [chan]` / `/names [chan]` | show a channel's nicklist (default: current window) |
| `/part [#chan] [reason]` / `/leave [#chan] [reason]` | leave the current or given channel and remove it from the tree |
| `/nick newnick` | change nickname |
| `/msg nick text` | send a private message |
| `/notice target text` | send a notice |
| `/query [nick]` | open or focus a private-message window, or close the current private chat with no nick |
| `:jump <#channel\|nick>` | focus an open channel or private chat, preferring the current server |
| `/whois nick` | show server information about a nick |
| `/who [mask]` | request a user list |
| `/me text` | send a CTCP ACTION |
| `/ctcp nick text` | send a raw CTCP request |
| `/ping nick` | send an IRC PING |
| `/away [message]` | set or clear away status |
| `/topic [text]` | query or set the current channel's topic |
| `/invite nick [#chan]` | invite a nick (current channel by default) |
| `/kick nick [reason]` | kick from the current channel |
| `/mode [target] [modes]` | query or set a mode |
| `/op`, `/deop`, `/voice`, `/devoice` | short forms of common channel modes |
| `/ban mask`, `/unban mask` | add or remove a channel ban |
| `/list [args]` | list channels |
| `/motd`, `/time`, `/version`, `/admin`, `/info`, `/links`, `/lusers`, `/stats [args]` | request server information |
| `/raw line` | send a raw IRC line (CRLF is appended) |
| `/close`, `/wc` | close the current non-server window |
| `/clear` | clear the current window's scrollback |
| `/reconnect` | reconnect the current server |
| `/quit [reason]` | disconnect and quit |
| `/help` | reminder of the above |

Anything else typed without a leading `/` is sent to the current channel or
private-message window. Typing in a server window tells you to pick a target.

## Authors

See [AUTHORS](AUTHORS) for project credits.

- Armin Jenewein - <a@bsd.pm> - Founder
- Johannes Findeisen - <you@hanez.org> - Contributor

## License

Copyright 2026 Armin Jenewein

The code of irc9 is licensed under the terms of the Apache-2.0 license. See
LICENSE for details.
