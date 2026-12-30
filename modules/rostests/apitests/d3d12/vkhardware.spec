#
# PROJECT:     LiberNT API tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Exports of the stand-in for vulkan-1.dll
# COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
#

@ stdcall vkGetInstanceProcAddr(ptr str)
@ cdecl SetHardwareLuid(ptr)
@ cdecl SetRefuseInstances(long)
