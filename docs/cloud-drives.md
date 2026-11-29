# Cloud drives

On Linux and Windows, AirLink opens OneDrive, Dropbox and Google Drive accounts in tabs of their own. Connect them in **Ayarlar → Bulut sürücüleri** (Settings → Cloud drives). Each connected account gets a tab where you can:

- browse its folders and search the drive, with previews of pictures and videos: the drive's own small pictures, fetched for the entries on the screen only. Where the drive has none, AirLink makes one of an entry on the screen: a picture (up to 64 MB) is fetched, made small and deleted at once; of a video, its first 24 MB, from which ffmpeg takes a frame where it is installed;
- download files, and upload them with **Yükle** (Upload) or by dragging them in;
- make folders, rename, and delete (to the drive's recycle bin);
- send a file straight to a paired device;
- see the used and free space;
- on Linux, mount the drive in the file manager with **Bağla** (Mount), next to the refresh button.

The code is in `core/airlink-cloud` (Rust, the providers' web APIs), `core/airlink-mount` (the mounted drives), `core/airlink-capi/src/cloud.rs` (the `airlink_cloud_*` C calls) and `app/src/cloud_state.*` with the screens in `app/src/ui_cloud.cpp`.

## Mounting a drive (Linux)

**Bağla** mounts the account's drive as a folder, `$XDG_RUNTIME_DIR/airlink/drives/<Provider (account)>`, and opens it. While it is mounted:

- **In the file manager:** the drive has a place in the sidebar, with a cloud icon, in Dolphin and KDE's file dialogs (`~/.local/share/user-places.xbel`) and in GNOME Files and GTK's dialogs (`~/.config/gtk-3.0/bookmarks`).
- **Working with files:** programs open, save, make, rename and delete files and folders in it as anywhere else. Deleted files go to the drive's recycle bin. Moving to another folder of the drive is a copy and a delete.
- **Browsing:** listing folders fetches names, sizes and times only, never the files.
- **Reading:** opening a file fetches nothing; each read fetches only the part it reads (HTTP ranges), more at a time while a program reads on in order (up to 16 MiB). What was read is kept in `~/.cache/airlink/drives` only while the file is open: nothing of the drive stays on the disk.
- **Previews:** as a folder is listed, AirLink fetches the drive's own small pictures of its pictures, videos and PDFs (never the files) and writes them into the desktop's thumbnail cache (`~/.cache/thumbnails/{normal,large,x-large}`, named and stamped as the freedesktop thumbnail spec says). Dolphin, GNOME Files and the rest find them there and show them. A file the drive has no picture of (Dropbox's videos) shows its icon; one the file manager asks for before its picture is in may show its icon until the folder is opened again.
- **Search indexes and thumbnailers:** the desktops' thumbnailers (KDE's, GNOME's, Xfce's) and file indexers (Baloo, Tracker / LocalSearch) are refused the files, so looking at a folder fetches nothing of them.
- **Writing:** a file opened to be changed is fetched whole, and a changed file goes up whole as it is closed (the providers have no partial uploads). The new version goes up first, then the old one goes to the recycle bin and the new one takes its name, so the file is never missing on the drive. A file that couldn't be sent stays in the cache, and the log says where.
- **What it doesn't show:** Google's items with no file form, such as shortcuts, forms and sites.

Pressing **Bağla** again unmounts the drive and takes its place out of the sidebars; removing the account does too. Mounted drives are unmounted as AirLink quits and mounted again as it starts (`<data dir>/cloud/mounts.json`).

It needs FUSE (`/dev/fuse` and `fusermount3`), which Linux desktops have.

## Mounting a drive (Windows, not tried on Windows yet)

On Windows 10 1709 and later, **Bağla** makes the drive a sync root with the Cloud Files API, as OneDrive does: `%USERPROFILE%\AirLink\<Provider (account)>`, with an entry in Explorer's navigation pane.

- **Browsing:** folders are listed as they are first opened, their files as placeholders.
- **Reading:** only the ranges read are fetched. A file's data is given back 3 seconds after it closes, unless "Always keep on this device" is set on it. Windows Search's indexer gets no data.
- **Changes:** deleting (to the recycle bin) and renaming in a folder go to the drive; moving to another folder is refused (copy and delete instead). New and changed files go up a moment after they settle.
- **Quitting AirLink:** the folder and its Explorer entry stay, the files unavailable until AirLink runs again. **Bağla** again takes them away, refused while something in it isn't sent up yet.
- **Not there yet:** previews in Explorer (they need a COM thumbnail provider), and Google's own documents.

## How signing in works

Signing in uses OAuth 2 with PKCE in the browser. AirLink opens the provider's sign-in page; once you allow access, the browser goes back to `http://localhost:47830/`, where AirLink waits for it.

- **The refresh token:** it goes to the system keyring: Secret Service on Linux (KWallet or GNOME Keyring), Credential Manager on Windows. Where no keyring answers, it goes to `<data dir>/cloud/tokens.json`, readable only by you.
- **The account list:** it is in `<data dir>/cloud/accounts.json`.
- **Removing an account:** this deletes both. The files in the drive stay as they are.

No AirLink server is involved: the computer talks to the providers directly.

## App registrations

Every provider signs in through an app registration. A build includes a provider only if it has that provider's registration. The registrations are looked up in this order:

1. `<data dir>/cloud/clients.json`, for using your own registration with any build:
   ```json
   {"onedrive": "<application id>", "dropbox": "<app key>",
    "gdrive": {"id": "<client id>", "secret": "<client secret>"}}
   ```
2. The environment at run time.
3. The environment at build time.
4. AirLink's own registration, built in. Dropbox and OneDrive have one so far.

The environment variables are `AIRLINK_ONEDRIVE_CLIENT_ID`, `AIRLINK_DROPBOX_CLIENT_ID`, `AIRLINK_GDRIVE_CLIENT_ID` and `AIRLINK_GDRIVE_CLIENT_SECRET`.

The release workflow builds with the repository variables of the same names, and with the secret `AIRLINK_GDRIVE_CLIENT_SECRET`. They are needed only for a provider without a built-in registration, or to replace it.

The registrations are public clients: their IDs are not secrets. Google's desktop "client secret" is not confidential either, by Google's own rules for installed apps.

Every provider gets the same redirect address: `http://localhost:47830/`.

### OneDrive (Microsoft Entra)

You need a Microsoft Entra tenant. A free Azure account comes with one.

1. In the [Microsoft Entra admin center](https://entra.microsoft.com), go to **App registrations → New registration**.
2. Fill in the registration:
   - **Name:** AirLink
   - **Supported account types:** *Accounts in any organizational directory and personal Microsoft accounts*
   - **Redirect URI:** platform *Public client/native (mobile & desktop)*, address `http://localhost:47830/`
3. Under **API permissions**, add the Microsoft Graph delegated permissions `Files.ReadWrite`, `User.Read` and `offline_access`.
4. The **Application (client) ID** on the overview page is `AIRLINK_ONEDRIVE_CLIENT_ID`.

### Dropbox

1. In the [App Console](https://www.dropbox.com/developers/apps), choose **Create app**.
2. Pick **Scoped access**, then **Full Dropbox**, and give it a name. The name must be unique across Dropbox.
3. On the **Settings** tab:
   - Add the redirect URI `http://localhost:47830/`. Dropbox matches it exactly.
   - Set **Allow public clients (Implicit Grant & PKCE)** to *Allow*.
4. On the **Permissions** tab, tick these and **Submit**:
   - `account_info.read`
   - `files.metadata.read` and `files.metadata.write`
   - `files.content.read` and `files.content.write`
5. The **App key** is `AIRLINK_DROPBOX_CLIENT_ID`.

A new app is in *development* status, which allows up to 500 users. Above that, Dropbox reviews it for *production*.

### Google Drive

1. In the [Google Cloud console](https://console.cloud.google.com), make a project. Under **APIs & Services → Library**, enable the **Google Drive API**.
2. Under **Google Auth Platform**, set up the consent screen:
   - **Branding:** the app's name and a support address.
   - **Audience:** *External*. Add your own Google account as a test user.
   - **Data access:** add the scope `https://www.googleapis.com/auth/drive`.
3. Under **Clients → Create client**, choose *Desktop app*. Its ID and secret are `AIRLINK_GDRIVE_CLIENT_ID` and `AIRLINK_GDRIVE_CLIENT_SECRET`.

AirLink's own Google registration is published ("In production") but not verified, because the full-Drive scope is restricted:

- **Who can connect:** anyone with a Google account, after a "Google hasn't verified this app" screen (**Continue**, under **Advanced** if needed).
- **How many:** at most 100 users in all, until Google verifies the app.
- **Sign-ins:** they don't expire. That 7-day limit applies only to apps in testing.
- **Verification:** for more users and no warning screen, Google needs a homepage and privacy policy on a verified domain, a demo video, its review, and a yearly CASA security assessment from an approved lab.

The release builds take AirLink's Google ID from the repository variable `AIRLINK_GDRIVE_CLIENT_ID` and its secret from the secret `AIRLINK_GDRIVE_CLIENT_SECRET`. They are kept out of the repository, which GitHub's secret scanning would flag.

### Opening to more users

- **Dropbox:** a new app is in *development* status, which allows 500 users. Before that, choose **Apply for production** in the App Console. Dropbox's review is free.
- **OneDrive:** anyone with a personal Microsoft account can already connect. Work and school accounts may need their organization's approval while the publisher isn't verified. Microsoft's publisher verification needs a Cloud Partner Program account.
- **Google Drive:** see above.

## Limits

- Google's own documents are downloaded as Office files (Docs → .docx, Sheets → .xlsx, Slides → .pptx, Drawings → .png); forms and sites can't be downloaded.
- Opening a folder found by search starts from the drive's root in the folder path.
- Android has no drive tabs: there, the providers' own apps reach their drives.
- Google's own documents can't be read in parts: opening one in a mounted drive exports it whole.
- A mounted drive's listing is fetched again at most every 20 seconds: a change made elsewhere shows up after that.
