# Publishing this repository

Everything in this folder is ready to be pushed to GitHub as it is. It serves two purposes at once:
the app's source, and a [Homebrew](https://github.com/aaayd/SPAppstore) repository.

## 1. Create the repository on GitHub

Name it **`Sensus-app`**. Do **not** add a README, a `.gitignore` or a licence on the site: they
are all here already.

## 2. Push (from this folder)

```sh
git init
git add .
git commit -m "fmplay Radio 0.1.0 for IHU 3.2"
git branch -M main
git remote add origin https://github.com/mastersimk/Sensus-app.git
git push -u origin main
```

If git asks for a password, use a **personal access token** (GitHub → Settings → Developer settings →
Personal access tokens → *Tokens (classic)* → `repo` scope) instead of your account password.

## 3. Add it to Homebrew in the car

**Homebrew** → **Repositories** → **Add repository** → type

```
mastersimk/Sensus-app
```

The app is then listed for everyone who adds that repository. To have it listed in the default
repository as well (`aaayd/SPAppstore-Repo`), open a pull request there with this folder's
`spappstore.json` entry and `packages/0x000000E1-0.1.0.vbf` — see that project's README.

## 4. For an update

```sh
# in the app project, with a higher Version/VersionName in app/app.conf
python build.py --app app usb AD
# then
python repo-tool.py add . <folder-with-the-new-vbf> --version 0.2.0 --ihu 3.2 \
    --author "fmplay Radio" --summary "..."
python repo-tool.py check .
git add . && git commit -m "fmplay Radio 0.2.0" && git push
```

The version must go **up** (`Version` in `app.conf` and `versionCode` in `spappstore.json`): a unit
skips a package it already has.

## What is in here

| Path | What |
|---|---|
| `app/` | the app's sources, `app.conf`, QML |
| `ihu/` | the build toolchain (Sensus-CarPlay-Core / SPAppstore) and the ported Helix AAC |
| `build.py` | builds the package and the `.vbf` |
| `tests/` | page renderer and the ARM-emulator run |
| `packages/`, `images/`, `spappstore.json` | the Homebrew repository part |
| `repo-tool.py` | aaayd's tool that maintains `spappstore.json` |
