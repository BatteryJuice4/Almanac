# The network

Revision 29 lets an app go online over Wi-Fi: fetch web pages and data with
`pda.fetch`, or open a connection of its own with `pda.connect` for other protocols. The
example **Fetch** (`sdk/examples/fetch.pda`) shows both: it loads web pages, and reads
Gemini capsules through a connection.

<div class="shots">
<figure><img class="shot" src="img/net-ask.png" alt="Asking the user"><figcaption>The first time, the user is asked</figcaption></figure>
<figure><img class="shot" src="img/net-hello.png" alt="A page fetched"><figcaption>A page fetched</figcaption></figure>
<figure><img class="shot" src="img/net-gemini.png" alt="A Gemini page"><figcaption>A Gemini capsule</figcaption></figure>
</div>

## Asking first

An app that uses the network says so in its manifest:

```json
{{#include ../../examples/fetch.pda/manifest.json}}
```

Without `"net": true`, every network call answers `"denied"`. With it, the first call
asks the user whether the app may go online. The answer is kept; the user can change it
in the launcher (hold the app's icon, then Info). When the answer is no, the calls
answer `"denied"` too, so show a message rather than trying again and again.

## Fetching

`pda.fetch(url)` starts a request and returns its id at once; it never waits. When the
answer has come, the system calls your `fetched(id, answer)`:

```lua
{{#include ../../examples/fetch.pda/main.lua:fetch}}
```

```lua
{{#include ../../examples/fetch.pda/main.lua:fetched}}
```

`answer.status` is the HTTP status (200 when all went well), `answer.body` the page,
`answer.type` its Content-Type and `answer.url` where it really came from after
redirects. `answer.headers` holds the rest, with names in lower case. When the request
failed, `answer.error` says why: `"offline"` (Wi-Fi is off), `"dns"` (no such host),
`"timeout"`, `"cert"` (the site's certificate is not from a trusted authority),
`"too_big"` and a few more ([the reference](reference.md) lists them all).

The system takes care of the details: redirects (up to five), gzip, cookies (each app
has its own jar, and the cookies that last are kept in your data folder), and its own
`User-Agent`. Addresses may be `http://` as well as `https://`.

To send something, give a table:

```lua
{{#include ../../examples/fetch.pda/main.lua:post}}
```

`method`, `headers` and `body` are what you'd expect. `max` limits how big an answer
you take (256 KB unless you say otherwise, at most 1 MB). The whole body comes to Lua as
one string, so keep `max` within what your app's memory can hold. `pda.cancel(id)` stops
a request you no longer want. Up to four requests and connections can be open at once.

## Connections

For protocols other than HTTP, open a connection: `pda.connect(host, port, {tls = true})`.
News comes to your `net(id, what, error)` function: `"open"` once connected, `"data"`
when bytes arrive (take them with `pda.receive(id)`), `"sent"` when there is room to send
more, `"closed"` when the other end has finished. Fetch reads a Gemini page this way:
it sends the address and collects what comes back until the capsule closes.

```lua
{{#include ../../examples/fetch.pda/main.lua:connect}}
```

Gemini capsules sign their own certificates, so no authority vouches for them.
`tofu = true` ("trust on first use") accepts the first certificate a capsule shows, and
remembers it. If a different one turns up later, the connection fails with
`"cert_changed"`. That can be a renewed certificate, or someone in the way. Tell the
user, and only call `pda.forget_cert(host, port)` if they decide to trust the new one.

## Being a good network citizen

- Fetch when the user asks for something, or on a timer measured in minutes, not
  seconds. The radio is the hungriest part of the device.
- Show that something is happening ("Loading..."), and what went wrong when it fails.
  `"offline"` usually just means Wi-Fi is off.
- Keep what you fetched in a file, so the app has something to show next time even
  without a connection.
- When the app stops, its requests and connections are closed. Nothing runs in the
  background.

## In the simulator

The simulator runs fake servers for names ending in `.test`: `www.test` (http and
https), `plain.test` (http only), `self.test` (a self-signed certificate) and the Gemini
capsule `gemini.test`. Join its Wi-Fi first (`wifi join HomeNet secret123` in a test
script, or Settings ▸ Wi-Fi). Builds with real networking reach real sites too. The
paths each fake server answers are listed in `sim/README.md`.
