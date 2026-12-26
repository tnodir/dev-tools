# icon

`optimize-png.bat` compresses PNG files losslessly in place by
[oxipng](https://github.com/oxipng/oxipng) at its maximum settings (Zopfli included), stripping
all the metadata; a file that can't be shrunk is kept as is:

```bat
optimize-png.bat <files, masks or folders>
```

- `oxipng` is taken from `PATH`.
- The folders are processed recursively.
