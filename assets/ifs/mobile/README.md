# IFS mobile texture variants

These PNGs are downscaled copies of the originals one directory above. The largest dimension is capped at 1024px and PNG compression is set to level 9. Original source files are retained unchanged.

Recreate from the repository root with the project optimizer (requires ImageMagick):

```sh
python3 Tools/optimize_assets.py assets/ifs --output assets/ifs/mobile \
  --max-dimension 1024 --force
```

Current three variants total about 5.46 MiB versus 10.66 MiB for the originals (48.7% smaller on disk). Their decoded RGBA footprint is 10 MiB versus 18 MiB (44.4% smaller). These are estimates for the image data only; GPU allocation, render quality and browser/device behavior have not been measured. The Kooche Abuzar WebGL target maps these variants to the world’s original texture paths at preload time; the Street Iran light package does not use the IFS textures. A real Emscripten build and browser/device verification remain outstanding.
