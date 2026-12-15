# FX III

FX III turns the external aux send into a third native effect on OP-XY OS 1.2.1.

In **Auxiliary**, press **8** for FX II, then **8** again to enable FX III. Keep pressing **8** to switch between the two editors.

- **Shift + M1** opens the effect picker.
- The **white encoder** in each instrument’s send menu sets how much goes to FX III.
- **Shift + M4** in FX III brings back external aux. Both share the same send level, so check it before switching back.

Keep the project’s `.xy` and `.oxy` files together. The `.oxy` file remembers the effect, its settings and whether FX III was on.

## Try the development build

Tested in the emulator only. Hardware behavior and CPU use are unverified.

Follow the [toolchain setup](../toolchain.md). From the SDK root, set `STOCK_OS` to your OS 1.2.1 loader and `OUT` to a fresh output path outside the checkout.

```sh
python3.13 -B sdk.py test --extension docs/fxiii/extension
python3.13 -B -E -s -S sdk.py build --collection "$PWD/docs/fxiii/collection.json" \
  --stock-os "$STOCK_OS" --profiling off --out "$OUT"
```

The collection enables FX III without adding instruments. Builds that omit the extension keep the standard sends.
