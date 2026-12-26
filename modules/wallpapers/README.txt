Wallpapers
===========

The JPEG wallpapers are resampled to 1920 px wide (Lanczos) and re-encoded as
progressive JPEG at quality 82 with metadata stripped. "Sea Bridge" ships
additionally as a PNG because the
experimental early splash (base/system/winlogon/splash.c) decodes the default
wallpaper with libpng before the shell is up. See LICENSE.txt for the governing
terms, current clearance status, and required provenance record.

|-------------------------|--------------|-----------------|-------------------------|
| Filename                | License      | Author          | Origin                  |
|-------------------------|--------------|-----------------|-------------------------|
| Calm Lake.jpg           | Restricted*  | Unrecorded      | magnific.com (Freepik)  |
| Feather Droplets.jpg    | Restricted*  | Unrecorded      | magnific.com (Freepik)  |
| Forest Canopy.jpg       | Restricted*  | Unrecorded      | magnific.com (Freepik)  |
| Lake Mountains.jpg      | Restricted*  | Unrecorded      | magnific.com (Freepik)  |
| Lugano Reflections.jpg  | Restricted*  | Unrecorded      | magnific.com (Freepik)  |
| Modern Villa.jpg        | Restricted*  | Unrecorded      | magnific.com (Freepik)  |
| Mountain Lake.jpg       | Restricted*  | Unrecorded      | magnific.com (Freepik)  |
| Night Sky.jpg           | Restricted*  | Unrecorded      | magnific.com (Freepik)  |
| Oil and Water.jpg       | Restricted*  | Unrecorded      | magnific.com (Freepik)  |
| Plant Textures.jpg      | Restricted*  | Unrecorded      | magnific.com (Freepik)  |
| Rain Lights.jpg         | Restricted*  | Unrecorded      | magnific.com (Freepik)  |
| Sea Bridge.jpg          | Restricted*  | Unrecorded      | magnific.com (Freepik)  |
| Sea Bridge.png          | Restricted*  | Unrecorded      | magnific.com (Freepik)  |
| Sunlit Meadow.jpg        | Unrecorded   | Unrecorded      | User supplied          |
| Misty Forest.jpg        | Unsplash     | Daniil Silantev | unsplash.com            |
| Fog Ridge.jpg           | Pexels       | raulling        | pexels.com              |
| LiberNT Waves.png       | See LICENSE  | Sabaoon Ullah   | Google Gemini (AI)      |
|-------------------------|--------------|-----------------|-------------------------|

* The exact content type and account tier are not recorded. These images must
not be pushed to upstream ReactOS or shipped in a public release until the
per-file redistribution rights required by LICENSE.txt are documented.

"Sunlit Meadow.jpg" was supplied as "8220trolley.jpg" and resampled to
1920 x 1239 using the same JPEG settings as the other wallpapers.
Its size is 321,869 bytes, down from 2,274,011 bytes. Its author and license
have not been supplied; the provenance record is in LICENSE.txt.

"Misty Forest.jpg" is the Unsplash photo "A bird flying over a forest at
night" by Daniil Silantev, free to use under the Unsplash License. It was
resampled from 4297 x 2792 to 1920 x 1248 using the same JPEG settings as the
other wallpapers. Its provenance record is in LICENSE.txt.

"Fog Ridge.jpg" is the Pexels photo of fog drifting across a conifer ridge by
the contributor "raulling", free to use under the Pexels License. It was
resampled from 7000 x 4667 to 1920 x 1280 using the same JPEG settings as the
other wallpapers. Its size is 324,085 bytes, down from 4,742,546 bytes. Its
provenance record is in LICENSE.txt.

"LiberNT Waves.png" is made from two AI-generated images: the dark one is the
background, the light one fills the shape of the LiberNT logo. It is a
2560 x 1440 RGB PNG without an alpha channel. Its provenance record is in
LICENSE.txt.

"Sea Bridge" is the default wallpaper. Changing it means updating
HKCU Control Panel\Desktop\Wallpaper in image/data/hivedef.inf.

The wallpapers are included in every built image.
