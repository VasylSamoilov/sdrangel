<h1>Cellular Tx plugin</h1>

<h2>Introduction</h2>

This plugin transmits the carriers of the cellular base stations. Put one on each transmitting device set that a [Cellular](../../feature/cellular/readme.md) network uses. Only one: a network does not start on a device set with two.

The plugin has no radio settings of its own. The Cellular feature gives it the carriers of all networks that use the device and the audio of each carrier. The plugin keeps a queue of audio for each carrier, modulates the FM, shifts the carriers to their place in the stream and adds them up, each at an equal share of the output. The sum stays about 1.4 dB below full scale: the channel filters overshoot a little when they band-limit the FM, and the output never clips. Set the output power with the gain of the device.

The queue holds the lead of the transmitter over the receiver and follows the small difference between the clocks of the two devices by resampling by at most 200 ppm. If the receiving and the transmitting device are on different SDRs the difference is typically a few ppm to a few tens of ppm. A queue that runs empty sends silence until it holds its whole lead again, so the delay does not shrink.

<h2>Interface</h2>

The top and bottom bars of the channel window are described [here](../../../sdrgui/channel/readme.md)

![Cellular Tx plugin GUI](../../../doc/img/CellularTx_plugin.png)

<h3>1: Stream</h3>

The Cellular button opens the Cellular feature, which runs the networks on this channel; it is green when there is one, and when there is none a click adds one (as the paging channels open the Message Center).

The center frequency and sample rate of the device and the lead of the queues in ms. When a queue had to restart because audio piled up while transmitting (more than 0.5 s over the lead), the number of restarts follows; each one is also in the log. The tooltip has the number of blocks received. Any sample rate from 96 kS/s works; a rate that is a multiple of 96 kHz (960 kS/s, 1.92 MS/s, 2.4 MS/s ...) needs a little less CPU, as no fractional resampler runs. Below 96 kS/s the plugin says the rate is not usable. It also says when the device is not running, and when it has no carriers (no network uses the device).

<h3>2: Carriers</h3>

One chip per carrier of the networks on the device, in the order of the networks and channels; with more than one network, each has its name above its chips. A chip shows:

* The channel number: on red when the carrier is transmitted, on green when a call is on it, in grey when it is configured but not transmitted now (an AMPS, TACS or JTACS voice channel without a call sends no power).
* The type of the channel (CC/PC, VC, CC/TC, TC ...).
* An amber warning triangle while its queue runs empty (audio came late in the last 10 s: the carrier had a gap); the tooltip has how often, then and since the start.
* Without a call, what the transmitter sends on it: AMPS, TACS and JTACS "overhead" (the overhead messages of the control channel) or "TX off"; NMT "calling" (the calling channel indication), "free" (the free traffic channel indication), "calling, free" (a combined CC/TC), "access, free", "test". With a call the step of the call and the number of the phone. The tooltip has it whole.
* The level of the speech of the call to the phone: the last 2 s during the call, the whole call dimmed after it. Where the samples are from -40 to +4 dB of the reference, every sample of the call, with the limit as a dotted red line.

The tooltip has the network, the offset of the carrier from the center of the stream in kHz, the milliseconds of audio in its queue and how many times the queue ran empty, and the numbers of the call's speech. The fill should stay near the lead. A queue that runs empty over and over means that the device takes audio faster than the receiver delivers it (or the lead is too small): the carrier then has gaps and phones lose frames. The chips go into more rows when the window is narrow.

<h2>Notes</h2>

* The carriers of one device share its output: the more carriers, the less power each one has.
* Transmitting needs a licence. Use a dummy load or an attenuator for tests with a receiver, and check that the frequencies are free before using an antenna.
