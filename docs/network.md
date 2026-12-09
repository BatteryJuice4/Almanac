# The network for card apps (pda.h revision 29)

Card apps' web requests and connections, added 2026-12-09 (decisions in
`docs/decisions.md`, "The network API for card apps"). The app maker's view is the
guide's "The network" chapter and `sdk/README.md`; this note is how it works inside.

## Pieces

| File | What |
|---|---|
| `os/appnet.c` | The service: the app's requests and connections (4 at once, `PDA_NET_MAX`), the `pda_http_*` / `pda_net_*` functions, the permission and the remembered certificates |
| `os/http.c` | The HTTP/1.1 client, shared with the weather service: `http_request()` adds methods, http://, ports, the caller's headers and body (sent in pieces), redirects, header and cookie hooks and a growing body |
| `os/cookie.c` | Each app's cookie jar (RFC 6265, simplified; pure, `tests/unit/test_cookie.c`) |
| `os/gzip.c` | gzip members on `os/inflate.c`; CRC-32 and length checked |
| `hal_net_cert()`, `HAL_NET_TLS_ANY` | The server certificate's SHA-256 and whether it chained to a trusted root; with `TLS_ANY` a failed check is only reported (board: an mbedTLS verify callback; simulator: OpenSSL, and the fake servers) |
| `sim/web_fake.c` | The simulator's servers for `.test` names (`sim/README.md`) |

## Flow

1. `pda_http_request()` checks the address, method, headers (`appnet_headers`: no Host,
   Content-Length, Connection, Transfer-Encoding or Cookie of the app's own) and sizes,
   then the permission: the manifest's `"net": true` (read from the running app's package
   folder, `pda_rt_package_dir()`, so Studio's projects work too), then the user's answer
   in `/flash/netperm.txt` (`id 1` or `id 0`; asked with an alert the first time, never
   while the screen is off). The answer is changed from the launcher's Info and forgotten
   when the app is deleted.
2. Everything the request needs is on the app heap (`pda_malloc`): the `http_t`, copies
   of the address, headers and body, the request's text, and a body buffer that starts
   at 4 KB and doubles up to `max_bytes`.
3. The device has 2 connections (`HAL_NET_MAX`), shared with Mail and the weather
   service: a request that finds none waits (`appnet_tick` tries every 250 ms).
4. `EVT_NET` goes to `appnet_handle` from `os_sys_handle`; a finished request is
   unpacked if gzipped (`inflate_t`, 34 KB, from the app heap for the moment) and
   `EVT_APPNET` is posted. `pda_rt_translate` turns it into `PDA_EVT_NET` only while the
   id is still live, so a stopped app's or a closed request's events never reach another
   app. The Lua runtime hands the whole answer to `fetched` and frees it.
5. Connections pass `hal_net_*` through with their own ids. With `PDA_NET_F_TOFU` they
   open with `HAL_NET_TLS_ANY`; on open, `hal_net_cert()` gives the hash, and
   `appnet_tofu_check` compares it with `/flash/tofu.txt` (`host:port hex`, 128 hosts,
   the oldest dropped). A certificate from a trusted authority replaces the kept one
   silently; an untrusted different one fails with `PDA_NET_E_CERT_CHANGED`.
6. When the app stops (`pda_rt_end`), everything is closed and cookies that outlive the
   app are written to `PDA/appdata/<id>/.cookies` (tab-separated lines).

## Memory

Static SRAM: about 1 KB (the slots and a few line buffers; the small files are read and
written a line at a time). Everything else is app heap, released with the app.

## Not done

- Requests while the app is closed (card apps have no background work).
- A per-request timeout: 30 seconds of silence ends any request.
- Client certificates (Gemini's identities), HTTP/2, keep-alive, proxies.
- A public-suffix list for cookies: each app's jar is its own, so a cookie for a suffix
  such as "co.uk" can only confuse that app's own requests.
- Measured on hardware: untested on the board, like the rest of `hal_net_*`.
