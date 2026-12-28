# Web Mike: use phones as microphones

Web Mike lets your guests sing into their own phones instead of plugging in microphones. There is no app to install:
each singer scans a code on the Performous screen, and a web page turns their phone into a microphone.

It is **off** until you turn it on.

## Is it for me?

**Turn it on if** you have more singers than microphones, or no microphones at all, and everyone is on your home Wi-Fi.

**Leave it off if**

- you already have enough microphones;
- you are on a network shared with strangers, such as in a hotel, café or student residence (see [Is it safe?](#is-it-safe));
- your Wi-Fi keeps devices apart, as many guest networks do. Phones will not be able to reach Performous.

You can mix the two: phones work alongside ordinary microphones, up to 16 phones at once.

## Getting started

**On the computer running Performous**

1. From the main menu, choose **Configure**, then **Audio**, then **Network Microphones**.
2. Pick how many phones may join, from 1 to 16.
3. Go back to the main menu. It now shows a web address, and usually a QR code.

**On each phone**

1. Join the same network as the computer.
2. Scan the QR code, or type in the address exactly as shown, including the part after the `#`.
3. The browser warns that the connection is not private or not trusted. This is expected, and
   [explained below](#why-does-my-phone-show-a-warning). Check that the address matches the one on your screen, then
   continue. Depending on the browser, look for *Advanced*, *Show Details* or *Proceed*.
4. Choose a colour. Performous shows your singing in that colour. If another singer has a similar one, you get
   the closest colour that stands out.
5. Tap the switch on the microphone, and allow the page to use the microphone when asked.

The switch then mutes and unmutes you. Keep the page open while you sing. If the connection drops, the phone reconnects
by itself.

The code changes every time Performous starts, so everyone scans it again then. Phones remember their colour, and usually
do not show the warning again.

To stop using Web Mike, set **Network Microphones** back to **Off**.

## Microphone slots

The number you pick under **Network Microphones** is the number of *slots*. Each phone that joins takes one, and keeps it
while the page stays open, even when it is muted or nobody is singing. While there are slots to spare, you can wait for your
turn as long as you like.

Closing the page frees the slot straight away. If a phone goes to sleep or loses the Wi-Fi, its slot is freed after a few
seconds. When it comes back it rejoins by itself, in the same slot if that is still free.

If every slot is taken when someone new joins, Performous looks for a phone that nobody has sung into for more than five
minutes, and gives its slot to the newcomer. This never happens during a song. The idle phone says so, and a tap on its
switch rejoins if there is room. If no phone has been idle that long, the newcomer is told that all microphones are in use.

A phone left switched on can mistake music from the speakers for singing, and so not count as idle. Mute your phone when you
have finished your turn.

## What does the phone send?

**Your voice is not sent or recorded.** The phone works out which note you are singing and how loudly, and sends only that.
It works this out in the same way as Performous does for an ordinary microphone.
It also means your voice will not come out of the speakers.

Performous also receives the colour you chose, your phone's address on the network, and basic details about the
browser to help with troubleshooting. Some of this is kept in the Performous log file on the computer. Everything travels
directly between the phone and the computer, not through a website or online account.

## Is it safe?

For karaoke at home, with people you know, yes. Three things protect you:

- **It is off by default**, and runs only while you have it turned on and Performous is open.
- **The connection is encrypted**, so others on the network cannot read or change what is sent.
- **Phones need a code** to join. It is the part of the address after the `#`, and is included in the QR code.

Good habits:

- Use it on a network you trust.
- Do not set up your router to make it reachable from the internet. It is meant for your local network only.
- Treat the address like a party invitation: anyone who has it, and is on your network, can join as a singer. It stops
  working when you close Performous, which makes a new code each time it starts.

### Why does my phone show a warning?

Browsers allow a page to use the microphone only over a secure connection, and that needs a *certificate*. A certificate
does two jobs:

1. **It encrypts the connection.** Performous makes its own certificate, called *self-signed*, and it uses the same strong
   encryption as other secure websites.
2. **It proves who you are talking to.** For a public website, an independent organisation that your phone already trusts has
   vouched for it. Nobody has vouched for the certificate your computer made for itself.

The warning is about the second job only. Think of a name badge: a self-signed certificate is one you wrote yourself, and a
public website's is an ID card issued by someone else. Both can be genuine, but only one has been checked.

**What is the actual risk?** Someone already on your network, with the skill and the motive, could pretend to be your
Performous computer. Your phone could not tell the difference, and a fake page that you allow to use the microphone *could*
listen to you. That is very unlikely among friends at home, which is why a self-signed certificate is good enough for a
karaoke game. It is also why Web Mike is not a good idea on a network full of strangers.

**Only skip this warning for the address on your own Performous screen.** On any other website, take it seriously.

## Using a trusted certificate (optional)

You can get rid of the warning with a certificate that your guests' phones trust. **Most people should not bother**: it takes
some technical confidence, and each phone needs setting up. It makes most sense for a household that uses the same few
phones all the time.

### Option 1: your own certificate authority

You create a private "authority", tell each phone to trust it, and have it vouch for your Performous computer. The free tool
[mkcert](https://github.com/FiloSottile/mkcert) does the hard part.

1. **Give the computer a fixed address.** In your router's settings, reserve an IP address for it. If the address changes,
   Performous goes back to a certificate of its own.
2. **Turn on Web Mike once**, so that Performous creates the [Web Mike folder](#the-web-mike-folder). Note the
   address it shows, for example `192.168.1.50`, then close Performous.
3. **Make the certificate.** Install mkcert, then run this in a folder of your choice, using your own address:

   ```
   mkcert -cert-file cert.pem -key-file key.pem 192.168.1.50
   ```

4. **Copy `cert.pem` and `key.pem` into the Web Mike folder**, replacing the two files there. Leave `names.txt` exactly as it
   is: Performous uses it to check that the certificate still fits. Keep a spare copy of your two files.
5. **Set up each phone.** Run `mkcert -CAROOT` to find the folder that holds `rootCA.pem`, and send **only that file** to the
   phone.
   - **iPhone and iPad:** open the file, install it from the *Profile Downloaded* entry in Settings, then turn it on under
     **Settings > General > About > Certificate Trust Settings**.
   - **Android:** search Settings for *CA certificate* and install the file there. The wording varies between phones, and
     some browsers, such as Firefox, may still show the warning.
6. **Start Performous** and open the address on a phone. The warning should be gone.

> **Keep `rootCA-key.pem` private.** It is in the same folder as `rootCA.pem`. Anyone who has it could impersonate *any*
> website to the phones you set up. Never copy it to a phone or share it. For the same reason, do not ask guests to install
> your authority on their phones; the one-off warning is safer for them.
>
> **Do not install the certificate that Performous makes for itself** as a trusted authority on a phone, either. Accepting
> the browser's warning is all it needs.

**When it expires:** Performous replaces a certificate that has less than 30 days left with one of its own, and the warning
comes back. Repeat steps 3 and 4 before then. The phones do not need setting up again.

### Option 2: a public certificate for your own domain name

If you own a domain name, a certificate from a public authority such as Let's Encrypt is trusted by every phone, with
nothing to install. Performous does not support this directly: it always shows its address as a number rather than a name,
and it may not send everything a phone needs to check a public certificate.

It takes a *reverse proxy*, a separate program such as [Caddy](https://caddyserver.com/) that holds the public certificate
and passes connections on to Performous. This is for people already comfortable running a web server:

- Point a name, such as `karaoke.example.com`, at the computer's local address.
- Get a certificate for that name. As the computer is not reachable from the internet, use the authority's DNS-based check.
- Have the proxy forward to `https://127.0.0.1:47301`, with WebSockets allowed, and accept Performous's own certificate there.
- Give guests `https://karaoke.example.com/#CODE`, using the code from the address Performous shows, which changes each time
  it starts. **The QR code on screen will still lead to the original address.**

## If something does not work

| What you see | What to try |
| --- | --- |
| No **Network Microphones** setting | This copy of Performous was built without Web Mike. |
| An address but no QR code | Type in the address. If it starts with `https://127.0.0.1`, the computer is not connected to a network. |
| The phone cannot open the page | Check that both are on the same network, and not a guest network. The computer's firewall must allow incoming connections on TCP port 47301, or whichever port the address shows. |
| "Performous has a new code" or "Wrong code" | Performous was restarted, or the address was mistyped. Scan the QR code again, or check the part after the `#`. |
| "All microphones are in use" | Raise the number under **Network Microphones**, or ask someone to close the page. See [Microphone slots](#microphone-slots). |
| The phone does not ask for the microphone | Allow the microphone for this page in the browser's site settings, then reload. |
| "Idle, so another phone has your microphone" | Tap the switch to rejoin. See [Microphone slots](#microphone-slots). |
| It worked before, but not today | The computer's address may have changed. Scan the QR code again. |

The buttons under the microphone on the page (**Browser**, **Session**, **Pitch** and **Log**) show what is working and what is not.
A red ✗ there means that the microphone cannot work. A **!** in a list is only a warning, for example that this browser cannot
keep the screen on.

## The Web Mike folder

Performous keeps its certificate in a folder called `webmike`:

| System | Location |
| --- | --- |
| Linux | `~/.config/performous/webmike` |
| macOS | `~/Library/Preferences/Performous/webmike` |
| Windows | `%APPDATA%\performous\webmike` |

To start afresh, close Performous and delete this folder. A new certificate is made the next time Web Mike runs,
and phones will show the warning again. Do not share `key.pem`: it is the certificate's private half.
