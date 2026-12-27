# Is my machine wearing out?

Record a fan, pump or washing machine while it runs well, then again in a few weeks. The page tells you what changed: new whines, knocks, hiss or rumble. It runs in the browser with nothing to install and no account.

**[Open it](https://colaco1123.github.io/machine-sound-check/)**

![A chart comparing a healthy fan with a worn one](docs/screenshot.png)

The built in demo, which uses made up sounds.

## How it works

- Three healthy recordings of 8 seconds set the normal range.
- Each recording becomes a small fingerprint: 46 loudness bands, narrow tones, and how often sharp sounds repeat.
- Overall loudness is removed, so holding the phone a bit closer does not count as a change.
- The browser's voice call noise removal is switched off, because it would erase the steady hum of a motor.

## What it cannot do

- It hears change, not causes. It cannot say that a bearing has failed.
- It has been tested on generated sounds, not yet on real failing machines. Reports from real ones are welcome.
- A different speed, load, room or phone position also changes the sound.
- If a machine smells hot, sparks or trips the power, switch it off whatever this page says.

## Privacy

There is no server, no tracking and no cookies. Sound is measured on your device and never stored or sent. Only the fingerprint is kept, in your browser.

## Run it yourself

There is no build step.

```bash
npm start   # serves the folder at http://localhost:8080
npm test    # needs Node 20 or later
```

The tests check the frequency maths against a direct calculation, and the comparison against generated healthy and worn fans, louder and quieter recordings, and bad recordings.

## Related tools

- [What was that light in the sky?](https://github.com/colaco1123/sky-light-finder)
- [Will solar work on my roof?](https://github.com/colaco1123/roof-solar-check)
- [Which cable is the slow one?](https://github.com/colaco1123/slow-cable-finder)

## Credits

[Atkinson Hyperlegible Next](https://www.brailleinstitute.org/freefont/) by the Braille Institute (OFL).

MIT licence. Built by Shay Colaco.
