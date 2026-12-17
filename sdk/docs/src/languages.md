# Languages

Your app can show its text in the user's language. The user keeps up to four languages
in order in **Settings ▸ Language**; your app lists the languages it has, and the system
picks the first of the user's that your app has when it starts.

![Settings ▸ Language with Swiss German first](img/lang-settings.png)

## Text is UTF-8

Every string the system gives you or takes from you is UTF-8: labels, fields, files,
`pda.tr`. The fonts draw the accented Latin letters of Western and Central European
languages, Greek (with tonos and dialytika) and Cyrillic (Russian, Ukrainian,
Belarusian, Bulgarian, Serbian and Macedonian letters). A letter the fonts don't have yet shows without
its accents, or as a box.

## Listing your languages

In `manifest.json`, list the languages as BCP 47 tags, your default first, and, if you
like, your app's name in each:

```json
{{#include ../../examples/fruit.pda/manifest.json}}
```

Without `"languages"` the app counts as English only. The launcher shows the name for the
user's language, and an app store can show the list.

## The text: string files

Put one file per language in your package's `lang/` folder, named by its tag:

```
fruit.pda/
  main.lua
  manifest.json
  lang/en.txt
  lang/de.txt
  ...
```

Each file is `key = text` lines:

```
{{#include ../../examples/fruit.pda/lang/de.txt}}
```

Then ask for the text by its key:

```lua
pda.title(pda.tr("title"))
```

A key missing from the user's file comes from your default language's file, so a
translation can be partial while you wait for a translator. A key in neither shows as
itself, so a missing one is easy to spot.

## Arguments and plurals

`{1}` to `{9}` in the text take `pda.tr`'s other arguments. When the first one is a whole
number, the plural form for it is looked up first:

```lua
{{#include ../../examples/fruit.pda/main.lua:count}}
```

Languages count differently, and the system knows their rules (CLDR's): English has
`apples.one` and `apples.other`; Polish has `apples.one` (1), `apples.few` (2–4, 22–24...)
and `apples.many` (5–21, 25...); French puts 0 under `one` too. Give each form your
language needs; `key.other` is the fallback.

![Fruit Stand in English](img/lang-fruit-en.png) ![The same in German](img/lang-fruit-de.png)

## Which language am I in?

`pda.app_language()` gives the tag your app shows, and `pda.language()` the user's whole
list, for an app that does more than look up text, such as formatting dates its own way
or choosing which dictionary to open.

The system's own screens are in English, Spanish, French, German and Japanese so far.

## Does it fit?

German and French words are often longer than English ones. Almanac Studio's **Device ▸ In
Every Language...** shows your first screen in each of your languages and names each text
that was cut short ([Almanac Studio](studio.md#in-every-language)). A screen test can check
too: `setting lang de,en`, then `usb connect` and `usb eject` (the packages are read again),
`cuts clear`, open your app and `cuts none`, which fails if anything was cut
([Testing your app](testing.md)).
