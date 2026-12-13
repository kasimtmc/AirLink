// AirLink's UI. The paired phone's files (a file manager) and its gallery, on a computer.
// The @Kompozable functions are Kotlin, turned into C++ by kompozc (one module with ui.cpp and
// the other ui_*.cpp files); the helpers they share are in ui_common.hpp.

#include "ui_common.hpp"

// What a device says instead of its files: none online, no permission on a phone, or a computer
// that doesn't share them.
@Kompozable
fun PhoneFilesProblem(error: String, onRetry: () -> Unit) {
    if (error == "no_phone") {
        EmptyState(AppIcons.Devices, tr("Bağlı cihaz yok"), tr("Eşleşmiş bir cihaz çevrimiçi olunca dosyaları burada görünür."))
    } else if (error == "not_shared") {
        Column(modifier = Modifier.fillMaxSize(), horizontalAlignment = Alignment.CenterHorizontally, verticalArrangement = Arrangement.Center) {
            EmptyState(AppIcons.Computer, tr("Bu bilgisayar dosyalarını paylaşmıyor"),
                       tr("O bilgisayarda AirLink'i açın, Ayarlar'da \"Dosyalarımı eşleşmiş cihazlarla paylaş\" anahtarını açın."))
            TextButton(onClick = onRetry) { Text(tr("Yeniden dene")) }
        }
    } else if (error == "no_permission") {
        Column(modifier = Modifier.fillMaxSize(), horizontalAlignment = Alignment.CenterHorizontally, verticalArrangement = Arrangement.Center) {
            EmptyState(AppIcons.Folder, tr("Telefonda izin gerekiyor"),
                       tr("Telefonda AirLink'i açın, Ayarlar > İzinler'de \"Dosyaları bilgisayardan kullan\" kartından tüm dosyalara erişim izni verin."))
            TextButton(onClick = onRetry) { Text(tr("Yeniden dene")) }
        }
    } else {
        Column(modifier = Modifier.fillMaxSize(), horizontalAlignment = Alignment.CenterHorizontally, verticalArrangement = Arrangement.Center) {
            EmptyState(AppIcons.Error, tr("Klasör açılamadı"), error)
            TextButton(onClick = onRetry) { Text(tr("Yeniden dene")) }
        }
    }
}

// Files and Gallery: a tab for each online paired device (phones first); the selected one's are shown.
@Kompozable
fun FileDeviceTabs(app: App) {
    val devices = app.fileDevices()
    val shown = app.filesPeer()
    if (devices.isEmpty()) return
    PrimaryScrollableTabRow(selectedTabIndex = devices.indexOfFirst { it.id == shown }.coerceAtLeast(0), modifier = Modifier.fillMaxWidth()) {
        devices.forEach { d ->
            LeadingIconTab(selected = d.id == shown, onClick = { app.setFilesPeer(d.id) },
                           text = { Text(d.name, maxLines = 1, overflow = TextOverflow.Ellipsis) },
                           icon = { Icon(AppIcons.forPlatform(d.platform), contentDescription = null) })
        }
    }
}

@Kompozable
fun PhoneFilesScreen(app: App) {
    Column(modifier = Modifier.fillMaxSize()) {
        FileDeviceTabs(app)
        Box(modifier = Modifier.fillMaxWidth().weight(1f)) { DeviceFiles(app) }
    }
}

@Kompozable
fun GalleryScreen(app: App) {
    Column(modifier = Modifier.fillMaxSize()) {
        FileDeviceTabs(app)
        Box(modifier = Modifier.fillMaxWidth().weight(1f)) { DeviceGallery(app) }
    }
}

// A device's files as a file manager (a phone's shared storage, a sharing computer's home folder):
// the path bar, the folder as a list or a grid; open a file (fetched, then opened here), download,
// rename, delete, a new folder, uploads (picked or dropped).
@Kompozable
fun DeviceFiles(app: App) {
    val cs = MaterialTheme.colorScheme
    val dir = app.phoneDir()
    val peer = app.filesPeer()
    val phoneOnline = peer.isNotEmpty()
    val isPhone = app.fileDevices().any { it.id == peer && it.platform == "android" }
    val clip = app.deviceClip()
    // This computer's clipboard: files copied (or cut) in its file manager, or copied paths, paste
    // here too (as copies). Copied there after a copy here: that one is the paste.
    val systemClip = clipboard()
    val systemText = clipboardManager()
    var copiedHere by remember { mutableStateOf(copiedPaths(systemClip, systemText.getText())) }
    LaunchedEffect(Unit) {
        while (true) {
            delay(1500)
            val now = copiedPaths(systemClip, systemText.getText())
            if (now != copiedHere) {
                copiedHere = now
                if (now.isNotEmpty()) app.clearDeviceClip()
            }
        }
    }
    val pasteCount = if (clip.paths.isNotEmpty()) clip.paths.size else copiedHere.size
    val paste = {
        if (clip.paths.isNotEmpty()) app.pasteDeviceFiles()
        else if (copiedHere.isNotEmpty()) app.uploadToPhone(copiedHere)
    }
    // Ctrl+V wherever focus is (the tabs, the list, nothing) while the folder is shown.
    PasteShortcut {
        if (dir.path.isNotEmpty()) {
            val fresh = copiedPaths(systemClip, systemText.getText())
            if (clip.paths.isEmpty() && fresh.isNotEmpty()) app.uploadToPhone(fresh) else paste()
        }
    }
    LaunchedEffect(peer) { if (phoneOnline && (dir.path.isEmpty() || dir.error.isNotEmpty())) app.openPhoneDir(dir.path) }
    var grid by remember { mutableStateOf(false) }
    var hidden by remember { mutableStateOf(false) }
    var selected by remember { mutableStateOf(listOf<String>()) }
    var newFolder by remember { mutableStateOf(false) }
    var folderName by remember { mutableStateOf("") }
    var confirmDelete by remember { mutableStateOf(listOf<String>()) }
    var dragging by remember { mutableStateOf(false) }
    // This folder kept the same as one chosen on the computer.
    val pickSyncFolder = rememberDirectoryPickerLauncher { folder ->
        if (folder != null) app.addSyncPair(folder.path, dir.path)
    }
    val syncedHere = app.syncPairs().any { it.phone == dir.path }
    LaunchedEffect(dir.path) { selected = listOf() }
    val drop = Modifier.dragAndDropTarget(
        shouldStartDragAndDrop = { e -> carriesFiles(e) },
        target = DragAndDropTarget(
            onDrop = { e ->
                dragging = false
                app.uploadToPhone(droppedFiles(e))
                true
            },
            onEntered = { dragging = true },
            onExited = { dragging = false },
            onEnded = { dragging = false },
        ),
    )
    if (!phoneOnline) {
        PhoneFilesProblem("no_phone", onRetry = {})
        return
    }
    if (dir.error.isNotEmpty() && dir.entries.isEmpty()) {
        PhoneFilesProblem(dir.error, onRetry = { app.refreshPhoneDir() })
        return
    }
    val shown = dir.entries.filter { hidden || !it.name.startsWith(".") }
    val open = { e: PhoneEntry ->
        if (e.dir) app.openPhoneDir(e.path) else app.downloadFromPhone(listOf(e.path), true)
    }
    val toggle = { e: PhoneEntry ->
        selected = if (selected.contains(e.path)) selected - e.path else selected + e.path
    }
    Column(modifier = drop.fillMaxSize().background(if (dragging) cs.secondaryContainer else cs.surface)) {
        Column(modifier = Modifier.fillMaxWidth().wrapContentWidth().widthIn(0.dp, 1100.dp).padding(start = 16.dp, end = 16.dp, top = 8.dp)) {
            Row(modifier = Modifier.fillMaxWidth(), verticalAlignment = Alignment.CenterVertically) {
                // Where we are, from the storage's root.
                Row(modifier = Modifier.weight(1f).horizontalScroll(rememberScrollState()), verticalAlignment = Alignment.CenterVertically) {
                    val crumbs = phoneCrumbs(dir, !isPhone)
                    crumbs.forEachIndexed { i, c ->
                        if (i > 0) Icon(Icons.Filled.KeyboardArrowRight, contentDescription = null, tint = cs.onSurfaceVariant)
                        TextButton(onClick = { app.openPhoneDir(c.path) }, enabled = i < crumbs.size - 1) { Text(c.name, maxLines = 1) }
                    }
                }
                if (selected.isNotEmpty()) {
                    Text(trf("{} seçili", selected.size), style = MaterialTheme.typography.labelLarge, color = cs.primary)
                    Tip(tr("Kopyala")) { IconButton(onClick = {
                        app.copyDeviceFiles(selected.toList(), false)
                        selected = listOf()
                    }) { Icon(AppIcons.ContentCopy, contentDescription = tr("Kopyala")) } }
                    Tip(tr("Kes")) { IconButton(onClick = {
                        app.copyDeviceFiles(selected.toList(), true)
                        selected = listOf()
                    }) { Icon(AppIcons.ContentCut, contentDescription = tr("Kes")) } }
                    Tip(tr("İndir")) { IconButton(onClick = {
                        app.downloadFromPhone(selected.toList(), false)
                        selected = listOf()
                    }) { Icon(AppIcons.Download, contentDescription = tr("İndir")) } }
                    Tip(tr("Sil")) { IconButton(onClick = { confirmDelete = selected.toList() }) { Icon(Icons.Filled.Delete, contentDescription = tr("Sil")) } }
                    Tip(tr("Seçimi kaldır")) { IconButton(onClick = { selected = listOf() }) { Icon(Icons.Filled.Close, contentDescription = tr("Seçimi kaldır")) } }
                } else {
                    if (pasteCount > 0) {
                        FilledTonalButton(onClick = paste, enabled = dir.path.isNotEmpty()) {
                            Icon(AppIcons.ContentPaste, contentDescription = null, modifier = Modifier.size(18.dp))
                            Spacer(modifier = Modifier.width(6.dp))
                            Text(trf("Yapıştır ({})", pasteCount))
                        }
                        if (clip.paths.isNotEmpty()) {
                            Tip(tr("Panodan çıkar")) { IconButton(onClick = { app.clearDeviceClip() }) { Icon(Icons.Filled.Close, contentDescription = tr("Panodan çıkar")) } }
                        }
                        Spacer(modifier = Modifier.width(8.dp))
                    }
                    FilledTonalButton(onClick = { app.pickAndUploadToPhone() }) {
                        Icon(AppIcons.Upload, contentDescription = null, modifier = Modifier.size(18.dp))
                        Spacer(modifier = Modifier.width(6.dp))
                        Text(tr("Yükle"))
                    }
                    Tip(tr("Yeni klasör")) { IconButton(onClick = {
                        folderName = ""
                        newFolder = true
                    }) { Icon(AppIcons.CreateNewFolder, contentDescription = tr("Yeni klasör")) } }
                    if (isPhone) {
                        Tip(if (syncedHere) tr("Bu klasör eşitleniyor") else tr("Bu klasörü bilgisayardaki bir klasörle eşitle")) { IconButton(onClick = { pickSyncFolder.launch() }, enabled = dir.path.isNotEmpty() && !syncedHere) {
                            Icon(AppIcons.Sync, contentDescription = if (syncedHere) tr("Bu klasör eşitleniyor") else tr("Bu klasörü bilgisayardaki bir klasörle eşitle"),
                                 tint = if (syncedHere) cs.primary else cs.onSurfaceVariant)
                        } }
                    }
                    Tip(if (hidden) tr("Gizli dosyaları gizle") else tr("Gizli dosyaları göster")) { IconButton(onClick = { hidden = !hidden }) {
                        Icon(if (hidden) AppIcons.Visibility else AppIcons.VisibilityOff,
                             contentDescription = if (hidden) tr("Gizli dosyaları gizle") else tr("Gizli dosyaları göster"))
                    } }
                    Tip(if (grid) tr("Liste görünümü") else tr("Izgara görünümü")) { IconButton(onClick = { grid = !grid }) {
                        Icon(if (grid) AppIcons.ViewList else AppIcons.GridView, contentDescription = if (grid) tr("Liste görünümü") else tr("Izgara görünümü"))
                    } }
                    Tip(tr("Yenile")) { IconButton(onClick = { app.refreshPhoneDir() }) { Icon(Icons.Filled.Refresh, contentDescription = tr("Yenile")) } }
                }
            }
            if (dir.loading) LinearProgressIndicator(modifier = Modifier.fillMaxWidth())
            if (!dir.loading && shown.isEmpty()) {
                Text(tr("Bu klasör boş. Dosyaları buraya sürükleyin ya da Yükle'ye basın."), color = cs.onSurfaceVariant,
                     modifier = Modifier.padding(16.dp))
            }
        }
        if (grid) {
            LazyVerticalGrid(GridCells.Adaptive(150.dp), modifier = Modifier.fillMaxSize().wrapContentWidth().widthIn(0.dp, 1100.dp),
                             contentPadding = PaddingValues(16.dp),
                             verticalArrangement = Arrangement.spacedBy(10.dp), horizontalArrangement = Arrangement.spacedBy(10.dp)) {
                items(shown) { e ->
                    PhoneEntryTile(app, e, selected.contains(e.path), onOpen = { open(e) }, onToggle = { toggle(e) },
                                   onDelete = { confirmDelete = listOf(e.path) })
                }
            }
        } else {
            LazyColumn(modifier = Modifier.fillMaxSize().wrapContentWidth().widthIn(0.dp, 900.dp), contentPadding = PaddingValues(16.dp),
                       verticalArrangement = Arrangement.spacedBy(6.dp)) {
                items(shown) { e ->
                    PhoneEntryRow(app, e, selected.contains(e.path), onOpen = { open(e) }, onToggle = { toggle(e) },
                                  onDelete = { confirmDelete = listOf(e.path) })
                }
            }
        }
    }
    if (newFolder) {
        AlertDialog(
            onDismissRequest = { newFolder = false },
            title = { Text(tr("Yeni klasör")) },
            text = {
                OutlinedTextField(value = folderName, onValueChange = { folderName = it }, singleLine = true, label = tr("Klasör adı"),
                                  modifier = Modifier.fillMaxWidth(),
                                  onSubmit = {
                                      newFolder = false
                                      if (folderName.isNotBlank()) app.makePhoneFolder(folderName.trim())
                                  })
            },
            confirmButton = {
                TextButton(onClick = {
                    newFolder = false
                    app.makePhoneFolder(folderName.trim())
                }, enabled = folderName.isNotBlank()) { Text(tr("Oluştur")) }
            },
            dismissButton = { TextButton(onClick = { newFolder = false }) { Text(tr("Vazgeç")) } },
        )
    }
    if (confirmDelete.isNotEmpty()) {
        AlertDialog(
            onDismissRequest = { confirmDelete = listOf() },
            title = { Text(if (confirmDelete.size == 1) trf("{} silinsin mi?", fileName(confirmDelete.first())) else trf("{} öğe silinsin mi?", confirmDelete.size)) },
            text = { Text(tr("Kalıcı olarak silinir; çöp kutusuna gitmez.")) },
            confirmButton = {
                TextButton(onClick = {
                    app.deletePhoneFiles(confirmDelete)
                    selected = listOf()
                    confirmDelete = listOf()
                }) { Text(tr("Sil")) }
            },
            dismissButton = { TextButton(onClick = { confirmDelete = listOf() }) { Text(tr("Vazgeç")) } },
        )
    }
}

// An entry's picture: the phone's small picture of an image or video once it is in, else its kind's icon.
@Kompozable
fun PhoneEntryPicture(app: App, e: PhoneEntry, size: Dp, big: Boolean) {
    val cs = MaterialTheme.colorScheme
    val thumb = if (!e.dir && phonePreviewable(e.name)) app.phoneThumb(e.path) else ImageBitmap()
    val shape = RoundedCornerShape(if (big) 12.dp else 8.dp)
    val box = if (big) Modifier.fillMaxWidth().aspectRatio(1f) else Modifier.size(size)
    val tinted = !e.dir && hasFileKindColor(e.name, "")
    Box(modifier = box.clip(shape).background(if (e.dir) cs.secondaryContainer else if (tinted) cs.surfaceContainerHighest else cs.primaryContainer),
        contentAlignment = Alignment.Center) {
        if (!thumb.empty()) {
            Image(thumb, contentDescription = null, contentScale = ContentScale.Crop, modifier = Modifier.fillMaxSize())
            if (isVideo(e.name)) {
                Icon(AppIcons.PlayCircle, contentDescription = null, tint = Color.White.copy(alpha = 0.9f), modifier = Modifier.size(if (big) 40.dp else 20.dp))
            }
        } else if (e.dir) {
            Icon(AppIcons.Folder, contentDescription = null, tint = cs.onSecondaryContainer, modifier = Modifier.size(if (big) 48.dp else 24.dp))
        } else if (tinted) {
            val tone = fileKindColor(e.name, "")
            Box(modifier = Modifier.fillMaxSize().background(tone.copy(alpha = 0.16f)), contentAlignment = Alignment.Center) {
                Icon(fileKindIcon(e.name, ""), contentDescription = null, tint = tone, modifier = Modifier.size(if (big) 48.dp else 24.dp))
            }
        } else {
            Icon(fileKindIcon(e.name, ""), contentDescription = null, tint = cs.onPrimaryContainer, modifier = Modifier.size(if (big) 48.dp else 24.dp))
        }
    }
}

@Kompozable
fun PhoneEntryRow(app: App, e: PhoneEntry, selected: Boolean, onOpen: () -> Unit, onToggle: () -> Unit, onDelete: () -> Unit) {
    val cs = MaterialTheme.colorScheme
    Card(modifier = Modifier.fillMaxWidth().clickable(onClick = onOpen),
         colors = CardDefaults.cardColors(containerColor = if (selected) cs.secondaryContainer else cs.surfaceContainerHigh)) {
        Row(modifier = Modifier.fillMaxWidth().padding(start = 4.dp, top = 4.dp, end = 4.dp, bottom = 4.dp), verticalAlignment = Alignment.CenterVertically) {
            Checkbox(checked = selected, onCheckedChange = { onToggle() })
            PhoneEntryPicture(app, e, 40.dp, false)
            Spacer(modifier = Modifier.width(12.dp))
            Column(modifier = Modifier.weight(1f)) {
                Text(e.name, style = MaterialTheme.typography.titleSmall, maxLines = 1, overflow = TextOverflow.Ellipsis)
                Text(phoneEntryLine(e), style = MaterialTheme.typography.bodySmall, color = cs.onSurfaceVariant, maxLines = 1)
            }
            if (!e.dir) Tip(tr("İndir")) { IconButton(onClick = { app.downloadFromPhone(listOf(e.path), false) }) { Icon(AppIcons.Download, contentDescription = tr("İndir")) } }
            PhoneEntryMenu(app, e, onDelete)
        }
    }
}

@Kompozable
fun PhoneEntryTile(app: App, e: PhoneEntry, selected: Boolean, onOpen: () -> Unit, onToggle: () -> Unit, onDelete: () -> Unit) {
    val cs = MaterialTheme.colorScheme
    Card(modifier = Modifier.fillMaxWidth().clickable(onClick = onOpen),
         colors = CardDefaults.cardColors(containerColor = if (selected) cs.secondaryContainer else cs.surfaceContainerHigh)) {
        Column(modifier = Modifier.fillMaxWidth().padding(8.dp)) {
            Box {
                PhoneEntryPicture(app, e, 0.dp, true)
                Checkbox(checked = selected, onCheckedChange = { onToggle() }, modifier = Modifier.align(Alignment.TopStart))
            }
            Row(modifier = Modifier.fillMaxWidth().padding(top = 6.dp), verticalAlignment = Alignment.CenterVertically) {
                Column(modifier = Modifier.weight(1f).padding(start = 4.dp)) {
                    Text(e.name, style = MaterialTheme.typography.labelLarge, maxLines = 1, overflow = TextOverflow.Ellipsis)
                    Text(if (e.dir) tr("Klasör") else humanSize(e.size), style = MaterialTheme.typography.bodySmall, color = cs.onSurfaceVariant, maxLines = 1)
                }
                PhoneEntryMenu(app, e, onDelete)
            }
        }
    }
}

// An entry's "more" menu: download, rename, delete.
@Kompozable
fun PhoneEntryMenu(app: App, e: PhoneEntry, onDelete: () -> Unit) {
    var menu by remember { mutableStateOf(false) }
    var renaming by remember { mutableStateOf(false) }
    var newName by remember { mutableStateOf("") }
    Box {
        Tip(tr("Diğer")) { IconButton(onClick = { menu = true }) { Icon(Icons.Filled.MoreVert, contentDescription = tr("Diğer")) } }
        DropdownMenu(expanded = menu, onDismissRequest = { menu = false }) {
            DropdownMenuItem(text = { Text(tr("İndir")) },
                             onClick = {
                                 menu = false
                                 app.downloadFromPhone(listOf(e.path), false)
                             },
                             leadingIcon = { Icon(AppIcons.Download, contentDescription = null) })
            DropdownMenuItem(text = { Text(tr("Kopyala")) },
                             onClick = {
                                 menu = false
                                 app.copyDeviceFiles(listOf(e.path), false)
                             },
                             leadingIcon = { Icon(AppIcons.ContentCopy, contentDescription = null) })
            DropdownMenuItem(text = { Text(tr("Kes")) },
                             onClick = {
                                 menu = false
                                 app.copyDeviceFiles(listOf(e.path), true)
                             },
                             leadingIcon = { Icon(AppIcons.ContentCut, contentDescription = null) })
            DropdownMenuItem(text = { Text(tr("Yeniden adlandır")) },
                             onClick = {
                                 menu = false
                                 newName = e.name
                                 renaming = true
                             },
                             leadingIcon = { Icon(Icons.Filled.Edit, contentDescription = null) })
            DropdownMenuItem(text = { Text(tr("Sil")) },
                             onClick = {
                                 menu = false
                                 onDelete()
                             },
                             leadingIcon = { Icon(Icons.Filled.Delete, contentDescription = null) })
        }
    }
    if (renaming) {
        AlertDialog(
            onDismissRequest = { renaming = false },
            title = { Text(tr("Yeniden adlandır")) },
            text = {
                OutlinedTextField(value = newName, onValueChange = { newName = it }, singleLine = true, label = tr("Yeni ad"),
                                  modifier = Modifier.fillMaxWidth(),
                                  onSubmit = {
                                      renaming = false
                                      if (newName.isNotBlank() && newName != e.name) app.renamePhoneFile(e.path, newName.trim())
                                  })
            },
            confirmButton = {
                TextButton(onClick = {
                    renaming = false
                    if (newName != e.name) app.renamePhoneFile(e.path, newName.trim())
                }, enabled = newName.isNotBlank()) { Text(tr("Kaydet")) }
            },
            dismissButton = { TextButton(onClick = { renaming = false }) { Text(tr("Vazgeç")) } },
        )
    }
}

// The phone's photos and videos, newest first, as a grid of small pictures; a click fetches one and
// opens it here, the boxes choose several to download.
// A device's photos and videos (a phone's gallery, a sharing computer's pictures and videos folders).
@Kompozable
fun DeviceGallery(app: App) {
    val cs = MaterialTheme.colorScheme
    val peer = app.filesPeer()
    val phoneOnline = peer.isNotEmpty()
    val items = app.galleryItems()
    val total = app.galleryTotal()
    val error = app.galleryError()
    var selected by remember { mutableStateOf(listOf<Long>()) }
    LaunchedEffect(peer) { if (phoneOnline && (items.isEmpty() || error.isNotEmpty())) app.loadGallery(false) }
    if (!phoneOnline) {
        PhoneFilesProblem("no_phone", onRetry = {})
        return
    }
    if (error.isNotEmpty() && items.isEmpty()) {
        PhoneFilesProblem(error, onRetry = { app.loadGallery(false) })
        return
    }
    Column(modifier = Modifier.fillMaxSize()) {
        Row(modifier = Modifier.fillMaxWidth().wrapContentWidth().widthIn(0.dp, 1100.dp).padding(start = 16.dp, end = 16.dp, top = 8.dp),
            verticalAlignment = Alignment.CenterVertically) {
            Text(if (selected.isNotEmpty()) trf("{} seçili", selected.size) else if (total >= 0) trf("{} fotoğraf ve video", total) else tr("Yükleniyor…"),
                 style = MaterialTheme.typography.labelLarge, color = if (selected.isNotEmpty()) cs.primary else cs.onSurfaceVariant,
                 modifier = Modifier.weight(1f))
            if (selected.isNotEmpty()) {
                FilledTonalButton(onClick = {
                    app.downloadFromPhone(items.filter { selected.contains(it.id) }.map { it.path }, false)
                    selected = listOf()
                }) {
                    Icon(AppIcons.Download, contentDescription = null, modifier = Modifier.size(18.dp))
                    Spacer(modifier = Modifier.width(6.dp))
                    Text(tr("İndir"))
                }
                Tip(tr("Seçimi kaldır")) { IconButton(onClick = { selected = listOf() }) { Icon(Icons.Filled.Close, contentDescription = tr("Seçimi kaldır")) } }
            } else {
                Tip(tr("Yenile")) { IconButton(onClick = { app.loadGallery(false) }) { Icon(Icons.Filled.Refresh, contentDescription = tr("Yenile")) } }
            }
        }
        if (app.galleryLoading() && items.isEmpty()) LinearProgressIndicator(modifier = Modifier.fillMaxWidth().padding(horizontal = 16.dp))
        if (!app.galleryLoading() && total == 0) {
            EmptyState(AppIcons.PhotoLibrary, tr("Galeri boş"), tr("Cihazdaki fotoğraf ve videolar burada görünür."))
        }
        val state = rememberLazyGridState()
        // Near the end: the next page.
        val nearEnd by remember {
            derivedStateOf {
                val info = state.layoutInfo
                info.visibleItemsInfo.isNotEmpty() && info.visibleItemsInfo.last().index >= info.totalItemsCount - 30
            }
        }
        LaunchedEffect(nearEnd, items.size) { if (nearEnd) app.loadGallery(true) }
        LazyVerticalGrid(GridCells.Adaptive(140.dp), state = state, modifier = Modifier.fillMaxSize().wrapContentWidth().widthIn(0.dp, 1100.dp),
                         contentPadding = PaddingValues(16.dp),
                         verticalArrangement = Arrangement.spacedBy(6.dp), horizontalArrangement = Arrangement.spacedBy(6.dp)) {
            items(items) { g ->
                GalleryTile(app, g, selected.contains(g.id),
                            onOpen = { app.downloadFromPhone(listOf(g.path), true) },
                            onToggle = { selected = if (selected.contains(g.id)) selected - g.id else selected + g.id })
            }
        }
    }
}

@Kompozable
fun GalleryTile(app: App, g: GalleryItem, selected: Boolean, onOpen: () -> Unit, onToggle: () -> Unit) {
    val cs = MaterialTheme.colorScheme
    val thumb = app.galleryThumb(g)
    Box(modifier = Modifier.fillMaxWidth().aspectRatio(1f).clip(RoundedCornerShape(8.dp)).background(cs.surfaceContainerHigh)
                       .clickable(onClick = onOpen)
                       .then(if (selected) Modifier.border(3.dp, cs.primary, RoundedCornerShape(8.dp)) else Modifier),
        contentAlignment = Alignment.Center) {
        if (!thumb.empty()) {
            Image(thumb, contentDescription = g.name, contentScale = ContentScale.Crop, modifier = Modifier.fillMaxSize())
        } else {
            Icon(if (g.video) AppIcons.Movie else AppIcons.Image, contentDescription = g.name, tint = cs.onSurfaceVariant)
        }
        if (g.video) {
            Row(modifier = Modifier.align(Alignment.BottomEnd).padding(6.dp).background(Color.Black.copy(alpha = 0.55f), RoundedCornerShape(6.dp))
                               .padding(horizontal = 6.dp, vertical = 2.dp), verticalAlignment = Alignment.CenterVertically) {
                Icon(Icons.Filled.PlayArrow, contentDescription = null, tint = Color.White, modifier = Modifier.size(14.dp))
                Text(videoLength(g.duration), style = MaterialTheme.typography.labelSmall, color = Color.White)
            }
        }
        Checkbox(checked = selected, onCheckedChange = { onToggle() }, modifier = Modifier.align(Alignment.TopStart))
    }
}
