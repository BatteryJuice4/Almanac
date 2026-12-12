# AIs for Studio's AI panel

Almanac Studio has an **AI** tab beside Output and Terminal: a chat about the project you
have open. The AI in it can read the project, look things up in this guide, suggest changes
to the code and the forms, run the app, look at the device's screen, use it, and run the
tests.

Studio has no AI of its own and favours none. A plugin brings one, and you choose which.

## Adding one

Two plugins come with Studio as examples, in alphabetical order:

| Plugin | The AI |
|---|---|
| **AI on This Computer** | a model you run yourself, in a program that offers "chat completions" on this computer. Nothing leaves it |
| **AI Service** | a service on the internet that offers "chat completions". You give its address, a model's name and a key from your own account there |

Many services and many programs for running models offer "chat completions"; their own pages
say so, and give the address. Other people's plugins are in the stores you add, under
**Plugins ▸ Manage Plugins... ▸ Browse**. A plugin that can be an AI asks for the permission
"Be an AI in the AI panel".

1. **File ▸ Open Example**, choose the plugin, then **Project ▸ Install Plugin**.
2. Turn it on in **Plugins ▸ Manage Plugins...** and agree to what it asks for.
3. Open your app, then the **AI** tab. If it needs something first, the line at the bottom
   says what; **Settings** opens the plugin's own page.

A key is kept in your computer's password store, never in the project.

## Using it

Write your question and press **Enter**. **Shift+Enter** starts a new line. The answer
comes as it is written, and each tool the AI uses is listed, with any picture it got.

- **A change to a file waits for you.** Studio opens the **AI Changes** page with the old
  lines and the new ones, and the AI waits until you decide. It works as for
  [AI programs](ai.md#deciding-about-changes), with the same setting for each project.
- **Stop** ends an answer or a tool. **Go On** asks again after a failure.
- **Add Screen** sends the device's screen with your question.
- **Ask AI...** is in the menu (right-click) of an entry in Problems, of a failed check in
  Tests and of a form in the designer. It writes the question for you to send or change.
- **New Chat** starts over. Opening another project does too, so one project's files never
  get into a conversation about another. A conversation is gone when Studio
  closes, unless you tick **Chats ▸ Keep This Project's Chats**. Kept chats stay on this computer, in
  Studio's own folder and not in the project; **Chats** opens or deletes them.
- After 30 answers in a row that only used tools, it stops until you press **Go On**.

A long chat sends everything said so far again with each question, so a new one for a new
subject is faster and costs less.

## What it costs

Beside New Chat is what this conversation used, as the plugin reports it. Click it to see
this month and to set a limit: once the limit is reached, Studio doesn't ask that AI again
until you raise it or the month ends. One answer can go past the limit, and your account
with the service has the real numbers.

## What is sent where

The line at the bottom of the tab says where the plugin sends your conversation. That is
what you write, and every file and screen the AI asks for. A service on the internet gets
all of it; its terms say what it may do with it.

To keep files back, add a file named `.aiignore` to the project, written like
`.gitignore`:

```
# not for AIs
keys.lua
private/
*.csv
!example.csv
```

An AI can't read, find or change those files, in the panel or as an
[AI program](ai.md). It can't see hidden files either. Running the app still uses them, and
what the app shows or prints can be seen.

An AI reads whatever is in your files, and can be misled by text in them. Look at its
changes before you accept them, above all in files from somebody else.

## Writing one

A provider is a plugin with the permission `ai`, and `net` (or `net.local` for programs on
the same computer). **AI Service** is a complete one to start from: its `chat.lua` does the
talking. [Plugins for Almanac Studio](studio-plugins.md) has the rest of what a plugin can
do.

```lua
local ai = studio.ai_provider{
  id = "chat",
  title = "My AI",
  sends_to = "ai.example",  -- who gets the conversation, shown to the user
  send = function(request, reply)
    -- ask the service, then:
    reply:text("Hello")
    reply:done()
  end,
  stop = function(id) end,   -- the user pressed Stop: end request `id`
  settings = function() end, -- the Settings button, if there is one
}
ai:models{"small", {id = "large-2", title = "Large"}}
ai:status("Press Settings and give your key.") -- why it can't be used yet; nil when it can
```

`ai:sends_to(text)` changes that name when the user picks another service.

### The request

`request` is the whole conversation each time:

| Field | |
|---|---|
| `id` | its number, for `stop` |
| `model` | the chosen model's id, or `""` without models |
| `system` | what the AI should know about Almanac and Studio |
| `messages` | the conversation, oldest first |
| `tools` | what it may use: `{name=, description=, schema=}`, the schema being JSON Schema |

A message is `{role=, content={...}}`. Its role is `"user"`, `"assistant"` or `"tool"`, and
its content a list of:

| `type` | In | Fields |
|---|---|---|
| `"text"` | all | `text` |
| `"image"` | user, tool results | `mime`, `data` (base64) |
| `"tool_call"` | assistant | `id`, `name`, `arguments` (a table) |
| `"tool_result"` | tool | `id` and `name` of the call, `error` (true or false), `content`: texts and images |
| `"kept"` | assistant | `data`: what your `reply:keep` gave, back in its place |

Every `tool_call` has its `tool_result` in the next message. The user may change the model or
the AI in the middle of a conversation; each provider sees only its own `kept` data.

### The reply

Call these as the answer comes, in its order:

| Call | |
|---|---|
| `reply:text(part)` | more of the answer, in Markdown. Whole characters only |
| `reply:tool_call{id=, name=, arguments=}` | a tool to run: a table, or JSON text as the AI wrote it |
| `reply:keep(data)` | something the service wants back unchanged later, such as signed notes |
| `reply:usage{input=, output=, cost=, currency=}` | tokens read and written, and the cost if you know it. Several add up |
| `reply:done(reason)` | the end. `"length"` when the answer was cut off |
| `reply:fail(why)` | the end too: what went wrong, for the user |

Studio runs the tools after `done`, then calls `send` again with their results. An error in
your plugin ends the answer and shows the error.

A streamed answer needs `studio.http` with `stream`, which gets the parts as they come, cut
anywhere. Give a long `timeout`: it is the longest wait between two parts.

### Keys

`studio.secret.set(name, value, fn)` and `studio.secret.get(name, fn)` keep a key in the
system's password store. A plugin gets only its own. On a computer without one `fn` gets the
reason; keep the key in a variable then, until Studio closes, and say so. Never write it to
the settings or the project, and never send it to another address than the one it is for.

### Testing it

`test.web` answers for the service, so no test needs a key:

```lua
test.web("https://ai.example/v1/chat/completions", 200, "data: ...")
test.start()
test.ai("chat", {id = 1, model = "", system = "", tools = {},
  messages = {{role = "user", content = {{type = "text", text = "Hello"}}}}})
test.wait(1000, function() return #test.ai_said() > 1 end)
test.equal(test.ai_said()[1], {type = "text", text = "Hi"})
```

`test.requests()` lists what the plugin sent. A streamed page comes in two parts, cut in the
middle, to find code that counts on whole lines.
