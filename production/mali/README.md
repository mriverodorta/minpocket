# Mali kernel port

These files adapt the pinned ARM Bifrost g25p0 driver to Linux 7.3.1.
`upstream.json` records the vendor source revision. Original ARM copyright
and GPL notices remain in the imported driver and UAPI headers.

The normal production build uses built-in Mali. It registers the GPU only
when the launcher confirms its second Home refresh, through the same deferred
worker previously used by Panfrost. Full Home drawing remains on the existing
CPU/DRM path. Artwork, descriptions, layout and the first-refresh definition do
not change. Set `MP1_GPU_DRIVER=panfrost` to build the alternative GPU backend.

Set `MP1_MALI_VENDOR` to the pinned vendor kernel tree when it is not available
at the private reference workspace's usual upstream path. `native/kernel.sh`
imports and ports that source before configuration, then applies
`production/mali/kernel.config`. The build rejects missing driver features.
Original ARM source notices remain intact. ARM's userspace driver is separate
from this GPL kernel port and retains its own license.

For isolated module comparisons, invoke `import-kbase.sh` with clean Linux and
vendor trees. Configure `CONFIG_MALI_BIFROST=m`, the `devicetree` platform,
devfreq and the matching kernel ABI. Module builds retain normal module_init.
Use a known-good boot payload as the recovery target.

The optional DebugFS initialization now checks for an absent vendor IPA
fallback model before accessing it or its mutex. The mainline OPP cooling port
does not initialize that vendor power model. Other GPU debug interfaces remain
available. The DEBUG_FS=y variant passed an actual module load, memory-interface
read, PS1 run and clean unload without warnings. Production keeps DEBUG_FS off.
The port also removes temporary per-stage diagnostic sleeps and uses a short,
untruncated debug workqueue name.

The complete Mali Home build qualified at 745, 741 and 741 ms across three warm
boots on 2026-11-18. These measurements run from U-Boot entry to the first
confirmed display refresh; they exclude earlier vendor firmware. Gzip level 9
reduced SD reads enough to outperform LZ4 for this full kernel. Production uses
that verified gzip path, while the minimal display experiment retains LZ4.
Set `MP1_KERNEL_COMPRESSION=lz4` to explicitly test the alternative. No artwork
or description was removed. GPU probing begins after the second refresh.

The production page-initialization loop now computes its linear vmemmap base
once per range, after any ZONE_DEVICE range adjustment. It retains the same
PFNs, page metadata and initialization order. The build requires
`CONFIG_SPARSEMEM_VMEMMAP=y` for this transformation. Panfrost builds retain
the original loop.

An earlier experiment aligned `memstart_addr` to a page boundary. That result
did not reproduce in the uninstrumented production layout, so the alignment
attribute is not shipped. The revised production loop qualified at 739, 748
and 740 ms with the complete Home screen. Its three-boot mean matches the
previous qualification, approximately 742.3 ms; do not claim a measured mean
whole-boot reduction from the original approximately 4 ms diagnostic result.

The port keeps runtime-PM ownership separate from global regulator or clock
state. The JM system-sleep callbacks use Linux's force-suspend/force-resume
helpers after the backend drains GPU work. This avoids a second direct call
to the runtime power callbacks and keeps generic PM-domain references balanced.
System resume restores GPU state and address spaces even if runtime power
was restored before the backend requested it. Runtime-on errors propagate
before the driver marks the GPU active.

The existing measured devfreq policy and workqueue adaptations remain intact.
The port does not suppress resource-accounting warnings or change display
refresh, emulation resolution, audio settings or black-frame insertion.
