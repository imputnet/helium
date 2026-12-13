<!--
Copyright 2026 The Helium Authors
You can use, redistribute, and/or modify this source code under
the terms of the GPL-3.0 license that can be found in the LICENSE file.
-->

# Keeping gpu_models.json up to date

Helium reports one common GPU model in place of the exact one. `gpu_models.json`
lists those models. It is kept by hand, by a person or an agent following this
page. Nothing downloads or rewrites it.

Never make a string up. Every name in the list must be one that real machines
report, taken from the source named below. If a source has no answer, leave the
field out: the real string is then reported unchanged.

## How the list is used

Dawn's `third_party/dawn/src/dawn/gpu_info.json` sorts every device id into an
architecture, such as `gen-12lp` or `rdna-2`. Each architecture gets one model
here. AMD's architectures get two, one for discrete cards and one for integrated
chips: the `discrete_devices` range on the vendor says which ids are discrete.

At build time `make_gpu_models.py` joins the list with Dawn's file. The build
fails if a model's device has no architecture any more, or if two models stand
for the same devices.

## When to go over it

At each Chromium milestone:

1. Build. A generator error means Dawn moved a listed device: pick a model for
   its new group as described below.
2. Compare Dawn's architectures with the list. A new one needs a model. One
   without a model is left alone, which is fine for hardware too rare to appear
   in the data.
3. Check that the listed strings still occur in current data, and the Linux
   names against the latest Mesa release.

Keep a model that is listed. Replacing it makes every user of it look as if they
changed their GPU. Replace it only if its string has stopped occurring.

## Where each value comes from

Models are named `<vendor>_<architecture>`, lower case, with `_integrated` for
AMD's integrated chips.

**`device_id` and `name`** are the most common real model of the group among
Chrome users on Windows, or on macOS for Apple. Take them from the fingerprint
network Apify publishes in its fingerprint-suite repository
(`packages/fingerprint-generator/src/data_files/fingerprint-network-definition.zip`):
the `videoCard` node gives the share of each renderer string per user agent.
The strings look like this, and the name and id go into the list as they are:

    ANGLE (Intel, Intel(R) UHD Graphics 620 (0x00005917) Direct3D11 vs_5_0 ps_5_0, D3D11)
    ANGLE (Apple, ANGLE Metal Renderer: Apple M4, Unspecified Version)

**`opengl_name`** is what the Linux OpenGL driver calls the same device. It
depends on the vendor:

- Intel: Mesa builds it from its device tables. In a Mesa release from
  archive.mesa3d.org, find the device id in `include/pci_ids/iris_pci_ids.h` or
  `crocus_pci_ids.h`. `CHIPSET(0x5917, kbl_gt2, "KBL GT2", "Intel(R) UHD
  Graphics 620")` gives `Mesa Intel(R) UHD Graphics 620 (KBL GT2)`. Mesa puts it
  together that way in `src/intel/dev/intel_device_info.c` and `iris_get_name()`.
- AMD: the string names the chip as the kernel reports it at run time, as in
  `AMD Radeon Graphics (radeonsi renoir ACO)`, so no table gives it. Use the
  most common string of the group among Chrome users on Linux in Apify's data.
  ANGLE has already cut the kernel versions and the commas from it there.
  `third_party/libdrm/src/data/amdgpu.ids` has the first half of the name for
  each device id, to check against.
- NVIDIA: nothing to list. The driver reports `<name>/PCIe/SSE2`, and
  `gpu_model.cc` swaps the name and keeps the rest.

**`core_counts`** are the logical core counts of machines that have an
integrated model, ascending. Add them from data that ties a GPU to a CPU, such
as Intel's processor specifications or Blender's Open Data, and leave out counts
that under 5% of such machines have. Discrete cards have none, as any CPU can
sit next to them.
