# TODO

## Control messages (source positions etc.)

- [x] **Send all changed values per tick.** `VirtualSourceMessenger` sent only
      one changed value per 30 Hz tick, always the first in the same order,
      so a source that kept moving held back the others. Now every changed
      value, in one bundle per tick (`ChangedValues`). Its thread also ran an
      empty loop, which kept one core busy. Not yet tested with WFS modules.
- [ ] **Timestamp control messages with PTP time.** Bundles currently carry the
      OSC time tag "immediately", and modules apply values on arrival, so
      position changes take effect about one presentation offset (~14 ms)
      before the audio they belong to plays. Set the bundle time tag to the
      timestamp of the matching audio packet (PTP time + presentation offset).
      Applies to `/vs`, and could extend to `/listener` and `/ambi/rmax`.
- [ ] **Apply time-tagged values on the module** when its PTP clock reaches the
      time tag (firmware, `teensy-audiosync`), so position changes line up with
      the audio. Needs a handover to the firmware side together with the item
      above.
- [ ] **Accept ADM-OSC as input** (`/adm/obj/<n>/x|y|z`, `/azim|elev|dist`,
      ...) in AnanasRenderer, mapped onto the source parameters, so external
      panners and show control can position sources. The internal protocol to
      the modules stays as it is.

## Speaker layouts

The server can only infer speaker positions from what modules announce for
the evenly spaced linear array. For arbitrary layouts it needs an explicit
description of where each speaker is and which module output drives it.
Positions stay on the server; the firmware never stores or hardcodes them.

- [ ] **Layout as data.** One entry per physical speaker: position
      (x, y, z, metres, array frame), orientation (needed by WFS to pick the
      speakers facing a source), and the module output it's connected to
      (module IP + output index). The IP identifies a module as reliably as
      its serial number: the firmware derives both from the Teensy's
      factory MAC address, so both stay the same across reboots and change
      together only if the board is replaced. Switch to the serial if module
      addressing ever changes (e.g. DHCP).
      Optional per speaker: delay, gain, subwoofer flag, "imaginary" (no
      output, for AllRAD).
- [ ] **Two types: `SpeakerLayout` and `RenderLayout`.**
      - `SpeakerLayout` (class): the editable room description; one entry per
        speaker (position, orientation, module IP, output). Private data,
        changed only through methods that keep it consistent and report
        plausibility problems; notifies listeners (UI, processor) on change.
        This is what the UI edits and the JSON file stores. No network state
        (connection status, firmware type) in it.
      - `RenderLayout` (read-only struct, formerly `ArrayLayout`): computed by
        the processor from `SpeakerLayout` + module list (connection status,
        firmware type, output count) + listener position, whenever any of
        them changes. Holds the positions per connected module for `/ss`,
        the source area (set by the processor), rmax, the speakers per
        technique and the WFS source limit. Passed to all renderers via
        `layoutChanged()`, so they all see one consistent state; they only
        copy finished values (e.g. into atomics for the audio thread).
      - Done so far: `RenderLayout::compute` works from a `SpeakerLayout`
        (minimal for now: position, module IP, output) and the module list;
        `generateLinearArray` creates one. Still to do: the editable class
        (methods per speaker, notification, save/load), z and orientation.
- [ ] **Edit the speaker positions in the UI first**, so they can be checked
      for plausibility before anything is saved: a table (position, z,
      orientation, module, output) next to the top-down view, which shows
      each speaker with its orientation and the module it belongs to.
      Point out what looks wrong: speakers at the same position, a module
      output used twice or not at all, speakers facing away from the
      listening area, and a listener or sources placed where the layout
      can't render them. Outputs without a speaker must be muted (needs the
      protocol extension below). Saving to a file comes afterwards (below).
      - Done: the Speakers tab shows the speakers in use with the problems
        `checkLayout` finds (no module, unknown or disconnected module,
        missing output, output used twice or unused, same position, WFS
        speaker off y = 0). With the custom layout, position, module and
        output are edited in the table, and speakers added and removed;
        "Copy linear array to custom" starts it from the linear array.
      - Done: **top-down view** (`LayoutView`), to scale with the same
        scale on both axes: in the Speakers tab next to the table (shared
        selection), and in the WFS tab as the XY view's background, with
        the sources over it in metres, zoom buttons and mouse wheel, and
        the slot selectors above their slots' speakers. Sources outside the
        zoomed view aren't drawn.
      - Still open: the checks for speakers facing away and for the
        listener or sources. (z and orientation are done.)
      - **Dragging in the top-down view** (later, after the view itself): in
        custom mode, drag speakers to move them, and rotate their facing
        direction (e.g. with a modifier key).
      - **Look-and-feel colours for the top-down view.** `LayoutView` draws
        speakers in their module's colour with a darker outline, and its
        grid and background, with hard-coded colours; the old
        `SpeakerIconComponent` took its colours from `WfsLookAndFeel`. Give
        `LayoutView` colour IDs set by the look-and-feel, like the rest of
        the UI. Not urgent.
      - Done: **bulk assignment.** "Assign to module..." gives the
        selected speakers, in table order, outputs 0, 1, 2... of a module
        (what a slot does in the linear array); "No module" clears them.
        More speakers than outputs: only the first ones are assigned.
- [x] **The current linear array becomes a generator** ("N modules, spacing
      d") that produces a `SpeakerLayout`, so the WFS workflow stays as it
      is. `/ss` keeps sending each module the positions of its outputs.
      `generateLinearArray` creates the `SpeakerLayout` from the
      settings in `LinearArraySetup` (number of slots, spacing, module per
      slot), which the processor owns and saves with the project. The
      module list only holds what modules report.
- [ ] **A layout made of parts**, e.g. a linear WFS array at the front plus
      an Ambisonics ring or dome around the listening area. Each part is
      either a generator with parameters (linear array; later ring, arc,
      dome) or an explicit list of speakers (edited or imported), and has
      a placement (offset, later rotation). The `SpeakerLayout` is the
      speakers of all parts together; `RenderLayout::compute` needs no
      change. "Linear array only" and "custom only" are layouts with one
      part.
      - Generated parts stay parametric, so a linear array keeps adapting
        to the modules' output counts. They're edited through their
        parameters; to move single speakers, convert the part to an
        explicit one (otherwise regenerating would overwrite the edits).
      - Done (2026-10-15): **source area as a setting**, independent of the
        speakers (`SourceArea` / `SourceAreaSetup`, step 1 of
        `docs-and-dev-notes/listener-centred-frame-plan.md`). x and y each
        from ... to, in metres, default ±5 m, clamped to ±10 m and at least
        1 m per axis; saved with the project, edited in the Speakers tab
        (four fields under the top-down view) and drawn in both top-down
        views. The normalised source parameters map onto it for both
        renderers and the XY view, so changing it moves the sources with
        it. Replaces the scaling to `outerSpeakerX` (gone, with its tests)
        and the y range −10 … +10 m. The listener parameters are in metres
        now (±10 m, default (0, −2 m)), so the listener stays put when the
        area changes. The WFS tab warns when the area's x reaches beyond
        the WFS modules' range (±2.25 m on legacy firmware).
      - The WFS firmware and `VirtualSourceMessenger` assume the array on
        y = 0, facing the listener. Keep WFS parts at their default
        position until speaker orientation (`/ss/<j>/nx|ny`) exists.
      - A dome needs z in `Speaker` and `/ss/<j>/z` (see protocol
        extensions below).
- [x] **Save and load the edited layout as an Ananas JSON file:** file-wide
      settings (format version, units, coordinate convention, reference
      point) plus the speaker list,
      and room for generators and new fields. Read and written with
      `juce::JSON`. Stored separately from projects, since it describes the
      room, not the piece; projects refer to it.
      Done: `LayoutFile` (format `ananas-speaker-layout`, version 1);
      "Save layout..." / "Load layout..." in the Speakers tab. Unknown
      fields are ignored, a non-zero z loads as 0 with a warning, and a file
      with errors isn't loaded at all.
      Still open: projects contain the custom layout itself; referring to a
      file instead (and reloading it when it changes) would be a separate
      step, if wanted.
- [ ] **CSV import and export of the speaker table only** (position,
      orientation, module IP, output), for editing in spreadsheets and
      importing from design tools. Fixed header row, decimal point, explicit
      separator (German Excel writes `;` and decimal commas).
- [ ] **Import/export of common formats:** IEM JSON (`LoudspeakerLayout`;
      also used by SPARTA), EBU ADM Renderer YAML (`az`/`el`/`r`, BS.2051
      names), SSR ASDF XML (`<reproduction_setup>`, cartesian with
      orientation, closest to Ananas). Their azimuth convention (0° front,
      counter-clockwise) matches the encoder's; converting the listener-centred
      spherical formats needs the listener position as reference. None of
      them can express "module IP, output"; that mapping stays
      Ananas-specific.
      Done: **IEM JSON import** ("Load layout..." recognises it, asks for
      the radius, or a scale if the file has real radii, and the centre,
      prefilled with the listener; speakers face the centre, sorted by
      channel, without modules; imaginary speakers left out). Open: IEM
      export, EBU ADM YAML (needs a small YAML parser), SSR ASDF.
- [ ] **Speaker identification:** play noise on one module output at a time,
      to find which physical speaker is wired where.
      "Noise" column in the Speakers tab, or clicking speakers in its view
      ("Speaker test"). Pink noise made by the module, after
      all rendering, at the same level for every speaker (`/identify`,
      `teensy-audiosync/docs/firmware-handover-identify.md`). Works on
      hardware.
- [ ] **Protocol extensions: height, orientation and gain per output.**
      **Agreed** with the firmware side in
      `teensy-audiosync/docs/firmware-handover-speaker-geometry.md`
      (proposal, firmware response and server response; the responses win
      where they differ). In short:
      one message per output, `/ss/<j>` with `x y z nx ny nz gain`
      (the facing direction is a 3-D unit vector; WFS uses its horizontal
      part, Ambisonics ignores it for now, and `nz` is reserved for tilted
      speakers, so they don't need another protocol change); a set id
      `/ss/id`, echoed in the announcement, so the server resends after a
      reboot (comparing echoed positions misses outputs at (0, 0)); new
      announcement fields `speakerProtocol` and `speakerSetId`; modules
      without them keep getting `/ss/<j>/x|y` (legacy stereo modules
      unchanged). From the responses: gain is 0 at boot until an output's
      first position arrives; `/ss/id` is a `uint32` sent as `int32`, never
      0; the announcement grows from 52 to 57 bytes.
      - **Why mute:** outputs no speaker uses get the position (0, 0) and
        play as a speaker at the origin; not sending a position isn't safe
        either, since modules keep whatever position they have. Only
        matters with custom layouts; in the linear array every output has a
        speaker.
      - **Ranges:** the WFS firmware clamps speaker x and y and source x to
        ±2.25 m (`MAX_X`), and source y to −3 … 10 m, so larger layouts and
        sources beyond these are silently clipped today (sources too: the
        server scales source x to `outerSpeakerX`). Agreed for protocol 1:
        **WFS speakers ±10 m; sources x ±10 m, y −10 … +10 m**, so sources
        can be anywhere in a room up to 20 m wide and 10 m deep, in front
        of the array (focused) and behind it. Legacy modules keep their old
        ranges; sources are multicast, so they just keep clamping.
      - **Server side: done** (works with today's modules, which stay on
        the legacy protocol; switches per module once it announces
        protocol 1):
        - `ClientAnnouncePacket` has `speakerProtocol` and `speakerSetId`
          (57 bytes); `ModuleInfo` keeps them (not saved).
        - `RenderLayout::moduleOutputs` holds one `OutputGeometry` per
          module output (position, z, facing, whether a speaker uses it),
          replacing the parallel position and height maps;
          `getSpeakers(type)` returns the used ones.
        - `sendSpeakerPositions`: protocol 1 gets `/ss/id` plus `/ss/<j>`
          (7 floats, gain 0 for unused outputs) via
          `SecondarySourceMessenger::sendGeometry`, resent when the echoed
          set id differs; ids from `nextSpeakerSetId` (never 0), sent as
          `int32`. Protocol 0 unchanged (`/ss/<j>/x|y`, echo of ss/0 and
          ss/1).
        - Limits per protocol: `getMaxPositionMetres` (±10 m on protocol 1,
          ±2.25 m before) in `checkLayout`, and the smallest limit of the
          WFS modules in use (`maxWfsPositionMetres`) for the array warning
          in the WFS tab.
        - Source y range −10 … +10 m (since 2026-10-15: the source area,
          see "A layout made of parts"); the listener's default stays at
          2 m in front of the array.
        - `tools/fake_module.py --speaker-protocol 1` (outside the repo, in
          `Ananas/tools`) announces protocol 1, prints the bundles it gets
          and echoes the set id, for testing without the firmware.
        - **Tested on hardware (2026-10-14) with Ambisonics modules:** set
          id echo, direction and symmetry, source height, alignment delay
          and muting of unused outputs all as expected (oscilloscope, no
          speakers; details in the handover's "Hardware test").
        - **Tested on hardware (2026-10-14) with a WFS module:** delays of
          virtual sources, speakers beyond 2.25 m, and secondary source
          selection by facing direction as expected; CPU 90 %. Focused
          sources come out mirrored in x (firmware, `cx = st + vt` in
          `faust/wfs.dsp`; reported in the handover). Still open: a hint in
          the WFS tab that legacy modules clip sources beyond their old
          range (±2.25 m, −3 … 10 m).
      - **Server side, independent of the firmware: done.**
        - `Speaker` has a height `z` and a facing direction (`Direction`, a
          3-D unit vector, default `(0, -1, 0)` towards the listener), in
          `CustomLayout`, the JSON format (`"z"`, `"facing": [x, y, z]`,
          both optional) and the mirror for the UI. The speaker table shows
          and, with the custom layout, edits z (m), facing (degrees, 0
          towards the listener, counter-clockwise seen from above) and tilt
          (degrees above the horizontal).
        - `checkLayout` warns about WFS speakers beyond the module's range
          (±10 m, or ±2.25 m on legacy firmware) and WFS speakers pointing
          (almost) straight up or down, and notes that WFS ignores heights.
        - The Ambisonics renderer's rmax uses 3-D distances
          (`RenderLayout::moduleHeights`).
        - Still open: a warning for speakers facing away from the listening
          area.

## WFS

- [ ] **Reference distance for focused sources from the server.** A focused
      source needs per-speaker delays `(maxHyp - hyp) / c`, so the speaker
      closest to the focus point fires last. Only the differences between the
      speakers form the focus; the firmware uses the largest distance
      *possible* within its position range as the reference (`maxHyp` =
      28.3 m at ±10 m, `faust/wfs.dsp` in teensy-audiosync), so every focused
      source carries a common offset of up to ~83 ms (about 67 ms more than
      with the old ±2.25 m range). The server knows the real layout: send the
      largest *actual* distance between any WFS speaker and the allowed focus
      area, e.g. `/wfs/maxhyp` on the WFS control group, the same value for
      all modules so they stay aligned (like `/ambi/rmax`). In a small lab
      that's a few metres instead of 28.3 m, so the offset nearly disappears;
      it also shrinks the delay jump when a source crosses the array line.
      Needs a firmware change too (use the received value, clamped to
      `maxHyp`).

## Ambisonics

- [x] Test with real Ambisonics firmware, once it implements
      `teensy-audiosync/docs/firmware-handover-ambisonics-interface.md`.
- [ ] Output gain over the network (`/levelout`).
- [ ] **Higher order.** Raise `Constants::AmbisonicOrder` (3rd order: 16
      channels) together with the firmware's decoder order; ideally modules
      announce the order they decode (`numSources = (N+1)²`) and the server
      uses the lowest. Measure the decoder's CPU cost per output first. For
      horizontal-only arrays, consider 2-D (circular) Ambisonics: 2N+1
      channels instead of (N+1)².
- [ ] **Subwoofers (bass management).** Runs on hardware; levels not yet measured.
      A role per speaker (table, layout file, project), and `BassManagement`
      (crossover, highpass for the full-range speakers, sub level, headroom;
      Speakers tab, saved with the project). `RenderLayout::compute` derives
      gain, role and crossover per output; Ambisonics modules on speaker
      protocol 2 get them as nine floats. Subs count for rmax. Contract:
      `teensy-audiosync/docs/firmware-handover-subwoofers.md`.
      Speaker protocol 3 (server and firmware): the server
      sends the lowpassed W as an extra channel (`BassFilter`), with
      selectable filter models and the highpass on the Ambisonic channels.
      Open: the sub gain (full-range speakers / subs, times the decoder's
      gain of W) is calculated, to be checked by measurement; WFS subs.
      - As of 2026-12-01 (GRAME studio, one sub, 80 Hz crossover): a sub level
        of 0 dB sounds OK by ear, not measured. On the peak meters the sub is
        about on par with the loudest full-range speakers, so headroom isn't
        the problem; they say nothing about the balance in the room.
      - [ ] Measure the sensitivity. The speaker test plays the same noise on
        every output (pink, -20 dBFS RMS, full range), so with a microphone at
        the listening position and a 1/3-octave analyser (no weighting, slow):
        average the full-range speakers over 200 Hz to 2 kHz, and the sub over
        40 to 80 Hz (its own lowpass well above that, or bypassed). Pink
        noise reads flat in 1/3 octaves, so the difference is the correction
        for the sub's amplifier or the sub level. Average several microphone
        positions: room modes move single bands by 10 dB or more.
      - [ ] Check the sum around the crossover (distance, delay, polarity):
        play pink noise or a sweep through the renderer and look for a dip at
        80 Hz; if there is one, compare with the sub's polarity inverted.
- [ ] **Decoder for irregular layouts.** With arbitrary speaker layouts (see
      "Speaker layouts"), the firmware's sampling decoder may need to be
      replaced or complemented, e.g. by AllRAD.
- [ ] **Source distance.** The encoder only used each source's direction
      (plane waves), so a source's distance from the listener had no effect.
      - Done (2026-10-15): `DistanceFilter` per source, before encoding:
        propagation delay d / c (interpolated, ramped per block, so moving
        sources get Doppler; up to 30 m, ~87 ms), gain 1/√d and a one-pole
        lowpass at 15 kHz · gain + 5 kHz, both as the WFS firmware's
        prefilter, so a source sounds alike on both. d is the 3-D distance
        from the listener (height included). Encode mode only; pass-through
        is untouched. Untested on hardware.
      - Done: each cue is a plugin parameter (`ambisonicsDistanceDelay`,
        `…Gain`, `…Lowpass`, default on), with toggles in the WFS tab next
        to the Ambisonics input selector. Switching the delay jumps instead
        of sweeping. The delay adds latency that differs from WFS (focused
        sources get up to ~83 ms there, virtual ones only relative delays).
      - Open: near-field (NFC-HOA) encoding
        with per-order filters, which only works for sources outside the
        reference radius.

## Timing and clocking

- [x] **Show the switch's PTP status in the switch table.** The PTP monitor
      answers without error even when nothing is synchronised, e.g.
      `[{".about":"ports are not running","name":"ptp1"}]`, or
      `"i-am-gm":"true"` (no time authority). The table kept showing the last
      drift and offset then. Now a status column (`SwitchPtpStatus`):
      following which clock, settled or not (100 ppm, 100 us), grandmaster,
      errors, no response; drift and offset only while it follows a clock.
      Tested with the switch.

- [ ] Adaptive resampling on the server, so audio devices other than the Teensy
      authority can be used without drift (see
      `../docs-and-dev-notes/clocking-and-resampling.md`).
- [x] **Reset PTP on the switch automatically** when it sends random times, as
      it did after the time authority's time had jumped back (the authority
      avoids that now). `PtpWatchdog`: if 10 messages in a row each agree with
      none of the 9 before, PTP is reset on the switch they come from, if it's
      in the list with its login; at most once a minute, and 3 times. Tested
      with the recorded times, not yet on hardware. Enabling PTP again is
      tried three times, so a reset doesn't leave it disabled.
- [ ] Investigate the timestamp corrections (about −12/+11 ms) seen right
      after adding a switch in the UI. The switch inspector started a `curl`
      process for every request then; it uses a socket now, so check whether
      they still occur.

## Robustness and cleanup

- [x] **Move setup values out of the plugin parameters.** The number of
      slots and the speaker spacing are no longer host-automatable
      parameters; together with the module per slot they live in
      `LinearArraySetup`, saved with the project. Parameters now only hold
      what changes during a piece: source positions and the Ambisonics
      listener (plus the UI settings below).
- [ ] **Move UI settings out of the plugin parameters as well.**
      `showModuleSelectors` (whether the slot selectors are visible) is a
      host-automatable parameter, but it's a view setting, not something
      to automate during a piece. Store it as plain saved state instead
      (or per editor). Check the Ambisonics input mode the same way: it
      selects where the Ambisonics stream comes from, which is more setup
      than performance.

- [x] **ValueTree usage: modules and switches as child nodes.** The
      processors mirror `ModuleList` and `SwitchList` into `persistentTree`
      as one `Module` / `Switch` child each (`toValueTree(true)`, with
      connection and PTP status), and the UI reads those. UI actions call
      `SwitchList::setSwitch` / `removeSwitch` / `requestPtpReset` directly
      instead of writing command flags into the tree (`handleEdit` is gone).
      Use the same pattern for the planned `SpeakerLayout`.
- [ ] **Remaining `var` data in the trees.** `dynamicTree` still holds the
      connected clients and the time authority as `var` objects
      (`ConnectedClients`, `TimeAuthority`).
- [ ] **`persistentTree` isn't what gets saved.** Despite its name, the
      project state is built separately in `getStateInformation` from the
      parameters plus `ModuleList` / `SwitchList::toValueTree()`;
      `persistentTree` is only the UI's copy. Either save the tree itself
      (one source of truth for user data), or rename it to reflect that it's
      a UI mirror.
- [x] **Remove `ModuleList::toVar()`.** The renderer plugin uses
      `toValueTree(true)`, and the Ananas Server plugin no longer listens to
      the module list (its UI has no module selectors).
- [x] **Update the `Modules` and `Switches` nodes in place.** The processors
      use `Utils::syncChildren` instead of `copyPropertiesAndChildrenFrom`:
      children are matched by a key property (`ip`, `identifier`) and only
      what differs is changed, so an open module drop-down no longer closes
      when a module announces itself.

- [x] **Survive the network interface going away.** When the USB Ethernet adapter was unplugged and
      plugged in again, macOS forgot the multicast memberships, and modules
      no longer showed up until REAPER was restarted; the same if REAPER was
      started without it. `InterfaceMonitor` looks for 192.168.10.10 twice a
      second: when it comes back (or on another interface), all sockets join
      their groups again (`LocalInterfaceWatcher`), and every 5 s in any case
      (does nothing if they're members). The volume bar says if the address
      is missing, or on several interfaces (e.g. an `lo0` alias left over
      from testing). Tested on hardware, by pulling the Ethernet cable (macOS
      removes the address then): sound, volume and positions come back by
      themselves, also if REAPER was started without the cable or without the
      adapter, and if another adapter takes over while REAPER runs. The
      message says what to set or check: cable, address, subnet mask (which
      adapter, only on macOS). Not tested: the sender for WFS modules.
- [ ] Authority announcement: check the received packet size, and guard
      `AuthorityInfo` with a lock (written by the listener thread, read by the UI).
- [ ] Ananas Server plugin: save and restore its state (switches).
- [ ] **Known, external: CLAP wrapper assertions** in debug builds
      (`clap-juce-wrapper.cpp:991` and `:1037`). The wrapper only supports
      mono and stereo buses, and AnanasRenderer has 8 source inputs and a
      9-channel Ambisonics input. Harmless: the wrapper still reports the
      right channel count, and audio works. The code is in the
      `clap-juce-extensions` submodule (its own `@TODO` for
      `CLAP_PORT_SURROUND` / `CLAP_PORT_AMBISONIC`), not in Ananas; check
      whether a newer version supports these port types when the submodule
      is next updated.

## Interoperability

- [ ] AES67 compatibility: RTP framing (L16/L24, RTP timestamps from PTP),
      1 ms packets as an option, the AES67 PTP media profile, SDP/SAP
      announcements, DSCP marking. Control (OSC) stays separate.
