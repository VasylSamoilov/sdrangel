<h1>Cellular plugin</h1>

<h2>Introduction</h2>

This feature runs analogue cellular base stations (NMT-450 and NMT-900) on the radios of SDRangel. Phones register, make and receive calls and send short messages. Calls to numbers that are not registered are answered by an echo or by music.

The feature holds the networks and all their protocol state. The radio part is done by two channel plugins, one on each device:

* [Cellular Rx](../../channelrx/cellularrx/readme.md) on the receiving device set: it receives the carriers of the phones.
* [Cellular Tx](../../channeltx/cellulartx/readme.md) on the transmitting device set: it transmits the carriers of the base stations.

A network is one base station with its own carriers, registered phones, calls and event log. Several networks may run at the same time, on the same radios or on different ones. A network uses exactly one receiving and one transmitting device set, which may be on different SDRs.

<h2>Setting up</h2>

1. Add a receiving device set with a Cellular Rx channel and a transmitting device set with a Cellular Tx channel.
2. Set the sample rate of both devices: any rate from 96 kS/s works (a multiple of 96 kHz such as 960 kS/s or 1.92 MS/s needs a little less CPU). The carriers of a network have to be inside the span of the device (75 % of the sample rate). Channel 1 of NMT-450 in Denmark is 463.000 MHz down and 453.000 MHz up, so a device at 453.3 MHz and one at 463.3 MHz with 960 kS/s carry the channels 1 to about 27.
3. Run both devices.
4. Add this feature, pick the device sets of the radios in the settings of the network (Networks tab), switch it on and press Start.

<h2>Interface</h2>

The window fits small screens: the tabs are on its side, the tables scroll, the settings of a network are in a dialog.

![Cellular feature GUI](../../../doc/img/Cellular_plugin_mobiles.png)

<h3>1: Start / Stop</h3>

Start takes the networks that are on to the air, Stop takes all networks off the air.

<h3>2: Summary</h3>

How many networks are on the air, the phones registered and the calls.

<h3>3: Options</h3>

Opens the options of the tester:

![Cellular options](../../../doc/img/Cellular_plugin_options.png)

* Transmit lead: how far the transmitters run ahead of the receivers. The lead is part of the round trip between a phone and the base station: the answer to a phone is late by the time the audio takes through the receiving device, the controller, the lead and the transmitting device. Keep the round trip below about 300 ms. If the transmit queues run empty (the Empty column of Carriers) the lead is too small. Taken when the tester starts.

<h3>4: Tabs</h3>

Mobiles, Test, Log, Networks and Carriers, below.

<h3>5: Mobiles</h3>

The phones the tester knows, its book, and the phones the networks hear (their identity in a frame for the channel it came on, or a roaming update), one row per phone. The first line has a dot for what it does (green in a call, orange ringing or paged, blue registered, grey heard, dark not seen), its name and number; the second line what is known of it: the country digit Y1 of the last network that heard it, its password K, SMS centre, voice mail number, short messages the centre keeps for it and an indicator that waits for it. The State column has what it does now and where it was heard last. Rows stay where they are.

What the tester learns of a phone goes into its record by itself: the password in its seizure frames (when two frames agree), the numbers it dials, the SMS centre it really sends to or fetches from (with the traffic area of the network), the traffic areas it was heard on.

![Record of a phone](../../../doc/img/Cellular_plugin_mobile.png)

Double click (or the pencil) opens the record: name, notes, password, SMS centre and voice mail number (pick one of the numbers it dialled or type one), voice mail code. Each value is marked learned or typed: a typed value stays, learning does not change it; clear it to learn it again. The book is kept with the settings (presets) and over restarts of the networks. The plus adds a phone by its number, the bin forgets one (a phone the networks hear comes back). Right click: the record, copy the number, the actions of the Test tab on the phone (by the network that heard it last, else the network of the Test tab), and forget.

<h3>6: Test</h3>

![Cellular Test tab](../../../doc/img/Cellular_plugin_test.png)

Actions of a network on one phone. Network: the network that does it. Phone: the country digit and the six digits, typed or one the network heard; below it what the phone does now.

* Call: the network calls the phone, registered or not; it rings, and when it answers it hears itself (echo, after 1 s) or music, as set in Other numbers. Hang up ends that call. Release ends any call of the phone from the network side.
* SMS: Send sends a short message to the phone; the log tells whether the phone took it. Keep leaves it in the SMS centre until the phone calls the centre for its waiting messages. Messages the phones send to the SMS centre are in the log too.
* Indicator: a message waiting indicator (SMS, voice mail, fax, e-mail, data). A phone that is idle is called without ringing for it and gets it in the clearing of that call; a phone in a conversation gets it at once and again in the clearing of its call; in another procedure of a call only in the clearing. When the phone is busy with something else the indicator is postponed and goes out when the phone is free (the log tells both). The SMS indicator tells the phone that messages wait in its SMS centre: a phone with SMS calls the centre by itself and asks for them; the log tells it, and a kept message goes to it then. The network cannot switch an indicator off: the phone does, e.g. the voice mail lamp when the user calls the voice mail. Seen with one NMT-450 phone: the voice mail lamp lit at once in a conversation; the SMS indicator made it fetch only when it came in a clearing alone, not when it came in the conversation (also not with the copy in the clearing that follows), and not while its message memory was full (it fetched as soon as there was room).
* Power: orders the phone in its call to high, medium or low power.
* Move: switches the call to another traffic channel of the network (any: the first free one).

<h3>7: Log</h3>

![Cellular Log tab](../../../doc/img/Cellular_plugin_log.png)

The events of all networks, of the tester itself, or of one network. A badge tells what a line is about: FRAME, CALL, SMS, IND (indicators), PWR (power), PHONE, TONE, NET (a network starts, stops, goes on the air), WARN. With Frames, every frame from the phones (with its quality and level) and every frame to them except the indications a channel sends all the time; a frame sent again and again is shown once with its count. In a short message call the frames of the data link are there too (DMS: DT with its number and its bytes as the other side takes them, the random number and its format, RR, NR, frames rejected by their check sum). Touch tones (DTMF) a phone sends in a call, keys pressed or a code it sends by itself (a voice mail code), are logged as a group when it has sent none for 2 s: "tones from 3726136: 123456". The view stays where it was scrolled to; at the end it follows the new lines. The bin clears it.

The record button writes the log into a .csv file as well (the save button picks the file; it is appended to, the header is written when it is new): every line of all networks and of the tester, with the frames, whatever the view shows, in the columns Date, Time, Network (empty for the tester), Kind (the badge) and Text. A frame sent again and again is a line with its count there too. The file is written by the feature, so it is written also without the window and with SDRangel's server (`logEnabled`, `logFilename` in the settings).

<h3>8: Networks</h3>

![Cellular Networks tab](../../../doc/img/Cellular_plugin_networks.png)

The networks of the tester. State: the tick puts the network on the air while the tester runs (a network is switched on or off without touching the others); the text next to it says what it does now: "on the air, 2 registered" in green; in red why it is off with the fix ("centre the transmitter on 880.7250 MHz (at 835.7250 MHz, 1920 kS/s it misses the downlink 880.5900 - 880.8600 MHz)", "the receiver is not running"); "off" (not ticked) or "on when started" (the tester stopped) in grey. The tooltip has the whole text. Devices: the device sets of the receiver and the transmitter (R0 / T1); the tooltip has their devices and centre frequencies as they are now. The plus button adds a network (off until switched on), the pencil (or a double click) opens the settings of the selected network, the bin removes it. Changed settings of a running network are taken with OK: the network starts again with them, and its calls are cleared. Renaming a network does not start it again. The settings of a network:

![Settings of a network](../../../doc/img/Cellular_plugin_network.png)


* Name: the name of the network.
* On the air while the tester runs: as the tick of State in the list.
* System: NMT-450 or NMT-900.
* Country: the frequency plan (channel numbers and frequencies) and the country digit of the traffic area. Countries that were not tried with a phone are marked untested.
* Country digit Y1: "country" sends the first digit of the traffic area that belongs to the country (DK 5, SE 6, NO 7, FI 8 ...). A value 0..15 (NMT-900 0..7) makes a test network with that digit on the frequency plan of the country. A phone takes only calling channels with the Y1 of its country selector, so test networks with different Y1 at the same time show which one a phone is set to.
* Traffic area: the second digit of the traffic area (1 to 9, up to 15 in some countries). Phones that were registered in another area register again.
* Area number: 1 to 4 keeps the phones of that area, none takes every phone.
* Phone power: the power level the phones send with, 3 is the highest.
* Carriers: the channels of the network, in a grid of the channels of the country plan in the order of their frequency (each row starts at the downlink frequency on its left), in sections by the groups of the standard: Ordinary, Extension (NMT-450 181-200, optional, subject to national regulation), Interleaved (12.5 kHz between the ordinary channels: NMT-450 201-380, optional; NMT-900 from 1024 up, which the phones have) and Interleaved extension (NMT-450 381-400). A click on the header of a section opens or closes it; its tooltip says what the standard says of the group. The ordinary channels, the interleaved channels of NMT-900 and every section with a carrier start open. A plan of one group has no headers. A click on a channel cycles free, CC, TC, CC/TC; right click: any type, and the supervisory tone of a traffic channel (auto, none, 1 to 4). Channels of other networks on the same devices are grey, channels outside the span of the devices dark; the tooltip of a channel has its frequencies. Under the grid: the span of the channels, the sample rate it needs, and whether the transmitter and the receiver of the network carry it (if not, the centre frequency that would, which the Centre button of the device sets). The same channels as text, kept with the grid: comma separated `channel:type[:supervisory]`. Every channel needs its type: `cc` (calling channel), `tc` (traffic channel), `cctc` (both), `actc`, `cca`, `ccb` (NMT-900) or `test`. A traffic channel may have a supervisory tone 1 to 4. Example: `1:cctc:1, 5:tc:2, 6:tc:3`. A network needs a calling channel and as many traffic channels as calls should run at once. When no channel gives a supervisory tone, the traffic channels get the tones 1, 2, 3, 4, 1 ... in turn. When one channel gives a tone, every traffic channel needs its tone; 0 is no tone, which is warned about: a call that loses the phone is not cleared. A network without a calling or without a traffic channel is warned about in its log.
* Compandor on speech, Send the number of the caller, Send the time of day: options of the network.
* SMS centre: the number the phones send short messages to. Empty: no short messages from the phones, but a phone whose record (Mobiles) has an SMS centre reaches the centre on that number, whatever this one is: pick the number it dialled for its messages in its record, and its next message comes through, without changing the network.
* Other numbers: what answers a call to a number that is not registered, echo or music.
* Receiver device set, Transmitter device set: the device sets with the Cellular Rx and the Cellular Tx channel of the network. The lists hold the device sets that have such a channel, with their device and centre frequency (R0 TestSource 453.000 MHz). A device set that is chosen but not there, or has no such channel, stays in the list with the reason, until another one is picked. Centre (next to each list) tunes the device so that it takes all the carriers of the network, while the dialog stays open; it is greyed when the device takes them already. The centre is the middle of the carriers, or half a carrier aside when a carrier is there (a carrier at the centre sits on the DC of the device).

A network is refused if its carriers do not fit one receiving and one transmitting device.

<h3>9: Carriers</h3>

![Cellular Carriers tab](../../../doc/img/Cellular_plugin_carriers.png)

The carriers of the networks: network, channel, type, frequencies, state of the channel, received level, milliseconds of audio in the transmit queue, number of times the queue ran empty, the phone the channel serves. A carrier that cannot go on the air is red, with the reason: a channel that is not in the plan of the country, a frequency outside the span of the device, or the frequency of a channel of another network on the same device.

Above the table, the uplink band as a strip: the span of each receiver (green), one bar per carrier at its uplink frequency, as high as its received level (-120 to 0 dB of full scale), in the colour of its type as in the channel grid. A bar is dim while the channel is idle and full while it serves a phone or does something, with the number of the phone in it; a carrier that is off has a red frame. A white frame flashes when frames came in on the channel since the last report (once a second). The tooltip of a bar gives the network, channel, type, frequency, state, level, frames received and phone.

In the tables of Networks and Carriers a right click on a cell copies its text, a right click on the header shows or hides columns, and a column is moved by dragging its header; the order and sizes of the columns are kept in the settings.

<h2>Web API</h2>

Settings (`GET`, `PUT`, `PATCH` on `/sdrangel/featureset/{n}/feature/{m}/settings`) and report (`GET .../report`) are documented in the web API documentation under `CellularSettings` and `CellularReport`. The actions on a phone are `POST .../actions` with `CellularActions` (`networkId`, `action`: call, hangup, release, sms, mwi, power, move, hold, forget, listen, audit, disabledtmf or flashinfo, `number`, `text`, `value`; the web API documentation says what each one does on NMT and on AMPS). The book of phones is `mobiles` in the settings: a `PATCH` or `PUT` with `mobiles` merges each item into the book by `system` and `number` (a new phone is added), the fields given become typed values (an empty string gives a field back to learning), and no network starts again for it; `forget` removes a phone from the book (the system is the one of the network given). `hold` is Keep of the Test tab. For `mwi` to a phone in a call, `text` `incall` sends the indicators only in the conversation and `clearing` only in the clearing sequence; empty sends them in both, as the Indicator button does. A `PATCH` with a `networks` list replaces the networks: those it names by `id` are changed and started or stopped as `enabled` says, those it does not name are removed; fields that are not given keep their value; a network that runs starts again when its settings changed. A `PUT` does the same and also starts the networks that run again, with the new settings.

<h2>Limits</h2>

* No calls between networks yet, only inside a network (phone to phone) and to the echo or music.
* Access control (which phones may register) is not implemented: every phone is taken.
* The AMPS and TACS standards are not implemented.
