// AirLink's UI. Devices: the device list, pairing, transfers, prompts and the phone's notifications.
// The @Kompozable functions are Kotlin, turned into C++ by kompozc (one module with ui.cpp and
// the other ui_*.cpp files); the helpers they share are in ui_common.hpp.

#include "qr.hpp"
#include "ui_common.hpp"

// Files handed to AirLink from outside (a file manager's "Send with AirLink", Android's share
// sheet): which device gets them.
// Files shared from outside (a file manager's "AirLink ile gönder", the command line): which
// device gets them. On a computer in a small window of its own, so it shows with AirLink's window
// hidden in the tray too; on a phone as a dialog over the app.
@Kompozable
fun ShareDialog(app: App) {
    val files = app.share()
    if (files.isNotEmpty() && app.ready() && !isDesktop()) {
        AlertDialog(
            onDismissRequest = { app.cancelShare() },
            icon = { Icon(AppIcons.Upload, contentDescription = null) },
            title = { Text(shareTitle(files)) },
            text = { ShareChoices(app) },
            confirmButton = { TextButton(onClick = { app.cancelShare() }) { Text(tr("Vazgeç")) } },
        )
    }
}

@Kompozable
fun ShareWindow(app: App) {
    val files = app.share()
    if (files.isNotEmpty() && app.ready()) {
        val state = rememberWindowState(size = DpSize(420.dp, 420.dp))
        Window(onCloseRequest = { app.cancelShare() }, state = state, title = tr("AirLink ile gönder")) {
            Surface(modifier = Modifier.fillMaxSize()) {
                Column(modifier = Modifier.fillMaxSize().padding(20.dp).verticalScroll(rememberScrollState()),
                       verticalArrangement = Arrangement.spacedBy(12.dp)) {
                    Row(verticalAlignment = Alignment.CenterVertically) {
                        Icon(AppIcons.Upload, contentDescription = null, tint = MaterialTheme.colorScheme.primary)
                        Spacer(modifier = Modifier.width(12.dp))
                        Text(shareTitle(files), style = MaterialTheme.typography.titleMedium, modifier = Modifier.weight(1f),
                             maxLines = 2, overflow = TextOverflow.Ellipsis)
                    }
                    ShareChoices(app)
                    Row(modifier = Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.End) {
                        TextButton(onClick = { app.cancelShare() }) { Text(tr("Vazgeç")) }
                    }
                }
            }
        }
    }
}

@Kompozable
fun ShareChoices(app: App) {
    val paired = app.pairedPeers()
    Column(verticalArrangement = Arrangement.spacedBy(8.dp)) {
        if (paired.isEmpty()) {
            Text(tr("Henüz eşleşmiş cihaz yok. Önce bir cihazla eşleşin."))
        } else {
            Text(tr("Hangi cihaza?"), color = MaterialTheme.colorScheme.onSurfaceVariant)
            if (app.canFling() && app.flingEnabled() && app.flingTarget().isNotEmpty()) {
                Text(trf("Ya da telefonu {} cihazına doğru fırlatın.", app.peerName(app.flingTarget())),
                     style = MaterialTheme.typography.bodySmall, color = MaterialTheme.colorScheme.primary)
            }
            for (peer in paired) {
                OutlinedButton(onClick = { app.shareTo(peer.id) }, modifier = Modifier.fillMaxWidth(), enabled = peer.online) {
                    Icon(AppIcons.forPlatform(peer.platform), contentDescription = null, modifier = Modifier.size(18.dp))
                    Spacer(modifier = Modifier.width(8.dp))
                    Text(if (peer.online) peer.name else trf("{} (çevrimdışı)", peer.name), modifier = Modifier.weight(1f))
                }
            }
        }
    }
}

// A paired device's own settings: those that apply between it and this device, each starting
// as Settings' (the default for every device). Closes only with İptal or Kaydet.
@Kompozable
fun DeviceSettingsDialog(app: App, peerId: String, onDone: () -> Unit) {
    val peer = app.pairedPeers().firstOrNull { it.id == peerId }
    DeviceSettingsBody(app, peerId, peer != null && peer.platform == "android", isDesktop(), onDone)
}

// (desktop: this device is a computer; phonePeer: the other one is a phone)
@Kompozable
fun DeviceSettingsBody(app: App, peerId: String, phonePeer: Boolean, desktop: Boolean, onDone: () -> Unit) {
    val cs = MaterialTheme.colorScheme
    val saved = app.deviceSettings(peerId)
    var clipboard by remember { mutableStateOf(saved.clipboard) }
    var batteryAlerts by remember { mutableStateOf(saved.batteryAlerts) }
    var proximityLock by remember { mutableStateOf(saved.proximityLock) }
    var audioAutoConnect by remember { mutableStateOf(saved.audioAutoConnect) }
    var callAudio by remember { mutableStateOf(saved.callAudio) }
    var screenAudio by remember { mutableStateOf(saved.screenAudio) }
    var pauseScreenAudio by remember { mutableStateOf(saved.pauseScreenAudio) }
    var mediaAudio by remember { mutableStateOf(saved.mediaAudio) }
    var fling by remember { mutableStateOf(saved.fling) }
    var advanced by remember { mutableStateOf(saved.advanced) }
    AlertDialog(
        onDismissRequest = {},  // (only İptal and Kaydet close it)
        icon = { Icon(Icons.Filled.Settings, contentDescription = null) },
        title = { Text(trf("{} ayarları", app.peerName(peerId)), maxLines = 1, overflow = TextOverflow.Ellipsis) },
        text = {
            Column(modifier = Modifier.heightIn(0.dp, 460.dp).verticalScroll(rememberScrollState()), verticalArrangement = Arrangement.spacedBy(4.dp)) {
                Text(tr("Bu ayarlar yalnızca bu cihaz için geçerli; diğer cihazlar Ayarlar'daki varsayılanları kullanır."),
                     style = MaterialTheme.typography.bodySmall, color = cs.onSurfaceVariant)
                DeviceSettingRow(tr("Pano içeriğini otomatik gönder"), tr("Pano içeriği bu cihaza otomatik gönderilir (güvenilir cihaz)."),
                                 clipboard, onChange = { clipboard = it })
                if (desktop && phonePeer) {
                    DeviceSettingRow(tr("Pil uyarıları"), tr("Pili azalınca ya da dolunca bildirim gösterilir."), batteryAlerts,
                                     onChange = { batteryAlerts = it })
                    DeviceSettingRow(tr("Uzaklaşınca kilitle"), tr("Bu telefon ağdan ayrı kalınca bilgisayar kilitlenir."), proximityLock,
                                     onChange = { proximityLock = it })
                }
                if (!desktop && !phonePeer) {
                    DeviceSettingRow(tr("Otomatik bağlan"), tr("Arama sesi açıksa görüşme başladığında Bluetooth bağlantısı kurulur."),
                                     audioAutoConnect, onChange = { audioAutoConnect = it })
                    DeviceSettingRow(tr("Konuşma sesini paylaş"), tr("Aramaların sesi bu bilgisayardan gelir."), callAudio,
                                     onChange = { callAudio = it })
                    DeviceSettingRow(tr("Ekran sesini paylaş"), tr("Ekranınızı bu bilgisayarda gösterirken medya sesi de gider."), screenAudio,
                                     onChange = { screenAudio = it })
                    DeviceSettingRow(tr("Müzik paylaşılırken ekran sesini durdur"), "", pauseScreenAudio, onChange = { pauseScreenAudio = it })
                    DeviceSettingRow(tr("Oynatıcı sesini aktar"), tr("Seçili oynatıcılar çalarken ses bu bilgisayara Bluetooth ile gider."), mediaAudio,
                                     onChange = { mediaAudio = it })
                    OutlinedButton(onClick = { app.chooseDevicePlayers(peerId) }, modifier = Modifier.padding(start = 4.dp)) {
                        Text(tr("Oynatıcıları seç"))
                    }
                    if (app.canFling()) {
                        DeviceSettingRow(tr("Fırlatarak gönder"), tr("Telefonu bu bilgisayara doğru itince gönderilir."), fling,
                                         onChange = { fling = it })
                    }
                    if (app.canUseAdvancedMode()) {
                        DeviceSettingRow(tr("Gelişmiş mod"), tr("Bu bilgisayar telefonun uygulamalarını kendi pencerelerinde açabilir."), advanced,
                                         onChange = { advanced = it })
                    }
                }
            }
        },
        confirmButton = {
            TextButton(onClick = {
                app.saveDeviceSettings(peerId, DeviceSettings(clipboard = clipboard, batteryAlerts = batteryAlerts, proximityLock = proximityLock,
                                                              audioAutoConnect = audioAutoConnect, callAudio = callAudio, screenAudio = screenAudio,
                                                              pauseScreenAudio = pauseScreenAudio, mediaAudio = mediaAudio, fling = fling,
                                                              advanced = advanced))
                onDone()
            }) { Text(tr("Kaydet")) }
        },
        dismissButton = { TextButton(onClick = onDone) { Text(tr("İptal")) } },
    )
}

@Preview(widthDp = 560, heightDp = 640)
@Kompozable
fun DeviceSettingsPhonePreview() {
    MaterialTheme(colorScheme = darkColorScheme()) { DeviceSettingsBody(appState(), "preview-phone", true, true, onDone = {}) }
}

@Preview(widthDp = 560, heightDp = 760)
@Kompozable
fun DeviceSettingsComputerPreview() {
    MaterialTheme(colorScheme = darkColorScheme()) { DeviceSettingsBody(appState(), "preview-computer", false, false, onDone = {}) }
}

@Kompozable
fun DeviceSettingRow(title: String, text: String, checked: Boolean, onChange: (Boolean) -> Unit) {
    Row(modifier = Modifier.fillMaxWidth().padding(vertical = 4.dp), verticalAlignment = Alignment.CenterVertically) {
        Column(modifier = Modifier.weight(1f)) {
            Text(title, style = MaterialTheme.typography.bodyLarge)
            if (text.isNotEmpty()) Text(text, style = MaterialTheme.typography.bodySmall, color = MaterialTheme.colorScheme.onSurfaceVariant)
        }
        Spacer(modifier = Modifier.width(12.dp))
        Switch(checked = checked, onCheckedChange = onChange)
    }
}

// The main screen's Aktarımlar / Bildirimler tabs, and clearing the shown one beside them.
@Kompozable
fun ActivityTabs(selected: Int, canClear: Boolean, onSelect: (Int) -> Unit, onClear: () -> Unit) {
    Row(modifier = Modifier.fillMaxWidth().padding(top = 16.dp), verticalAlignment = Alignment.CenterVertically) {
        PrimaryTabRow(selectedTabIndex = selected, modifier = Modifier.weight(1f)) {
            Tab(selected = selected == 0, onClick = { onSelect(0) }, text = { Text(tr("Aktarımlar")) })
            Tab(selected = selected == 1, onClick = { onSelect(1) }, text = { Text(tr("Bildirimler")) })
        }
        if (canClear) {
            Tip(tr("Tümünü temizle")) { IconButton(onClick = onClear) {
                Icon(AppIcons.ClearAll, contentDescription = tr("Tümünü temizle"), tint = MaterialTheme.colorScheme.primary)
            } }
        }
    }
}

@Preview(widthDp = 560, heightDp = 200)
@Kompozable
fun ActivityTabsPreview() {
    MaterialTheme(colorScheme = darkColorScheme()) {
        Surface {
            Column(modifier = Modifier.padding(16.dp)) {
                ActivityTabs(1, true, onSelect = {}, onClear = {})
                ActivityTabs(0, false, onSelect = {}, onClear = {})
            }
        }
    }
}

@Kompozable
fun DeviceList(app: App, clipboard: ClipboardManager, onOpenSettings: () -> Unit) {
    val transfers = app.transfers()
    val paired = app.pairedPeers()
    val nearby = app.nearbyPeers()
    val notifications = app.phoneNotifications()
    var forgetting by remember { mutableStateOf("") }
    var settingsFor by remember { mutableStateOf("") }
    var replyTo by remember { mutableStateOf(PhoneNotification()) }
    var replyText by remember { mutableStateOf("") }
    var manualAddress by remember { mutableStateOf("") }
    var pairByAddress by remember { mutableStateOf(false) }
    var allTransfers by remember { mutableStateOf(false) }
    var activityTab by remember { mutableStateOf(0) }  // 0 transfers, 1 notifications

    LazyColumn(
        modifier = Modifier.fillMaxSize().wrapContentWidth().widthIn(0.dp, 760.dp),
        contentPadding = PaddingValues(16.dp),
        verticalArrangement = Arrangement.spacedBy(8.dp),
    ) {
        val missing = missingPermissions(app)
        if (missing > 0) {
            item { MissingPermissionsBanner(missing, onOpenSettings) }
        }

        item { SectionTitle(tr("Eşleşmiş cihazlar")) }
        if (paired.isEmpty()) {
            item { NoPairedDevices() }
        } else {
            items(paired) { peer ->
                PairedPeerCard(
                    peer = peer,
                    onSendFiles = { app.pickAndSend(peer.id) },
                    onDropFiles = { paths, uris -> app.sendDropped(peer.id, paths, uris) },
                    onSendClipboard = { app.sendClipboard(peer.id, clipboard.getText()) },
                    onForget = { forgetting = peer.id },
                    onShowScreen = { app.startScreen(peer.id) },
                    onControl = { app.startDesktop(peer.id) },
                    onRemote = { app.startRemote(peer.id) },
                    onTrust = { app.setTrusted(peer.id, it) },
                    onRename = { app.renamePeer(peer.id, it) },
                    onSettings = { settingsFor = peer.id },
                    battery = app.phoneBattery(peer.id),
                    onFind = { app.findPhone(peer.id, it) },
                )
            }
        }

        // Transfers and the phone's notifications, as two tabs; beside them, clearing the shown one
        // (the finished transfers; every notification, on the phone too).
        if (transfers.isNotEmpty() || notifications.isNotEmpty()) {
            val shownTab = if (activityTab == 0 && transfers.isEmpty()) 1
                           else if (activityTab == 1 && notifications.isEmpty() && transfers.isNotEmpty()) 0
                           else activityTab
            item {
                ActivityTabs(shownTab,
                             canClear = if (shownTab == 0) transfers.any { !it.active() } else notifications.isNotEmpty(),
                             onSelect = { activityTab = it },
                             onClear = { if (shownTab == 0) app.clearFinishedTransfers() else app.dismissAllPhoneNotifications() })
            }
            if (shownTab == 0) {
                // The running ones and the latest few finished ones; the rest on request.
                val shown = if (allTransfers) transfers else recentTransfers(transfers, 3)
                if (transfers.isEmpty()) item { Hint(tr("Aktarım yok"), loading = false) }
                items(shown) { t -> TransferRow(t, app.peerName(t.peerId), onCancel = { app.cancelTransfer(t.id) }) }
                if (shown.size < transfers.size) {
                    item {
                        TextButton(onClick = { allTransfers = true }) { Text(trf("Tümünü göster ({})", transfers.size)) }
                    }
                }
            } else {
                if (notifications.isEmpty()) item { Hint(tr("Telefonda bildirim yok"), loading = false) }
                items(notifications) { n ->
                    PhoneNotificationCard(n, app.peerName(n.peerId),
                        onDismiss = { app.dismissPhoneNotification(n) },
                        onReply = { replyTo = n })
                }
            }
        }

        item { SectionTitle(tr("Yakındaki cihazlar")) }
        if (nearby.isEmpty()) {
            item { Hint(tr("Aranıyor… Diğer cihazda AirLink açık ve aynı ağda olmalı."), loading = true) }
        } else {
            items(nearby) { peer -> NearbyPeerCard(peer, onPair = { app.pair(peer.id) }) }
        }
        item {
            if (pairByAddress) {
                OutlinedCard(modifier = Modifier.fillMaxWidth()) {
                    Column(modifier = Modifier.fillMaxWidth().padding(16.dp), verticalArrangement = Arrangement.spacedBy(8.dp)) {
                        Text(tr("IP adresiyle eşleştir"), style = MaterialTheme.typography.titleSmall)
                        Text(tr("Ağ keşfi çalışmıyorsa diğer cihazın IP adresini yazın. Varsayılan bağlantı noktası 47820."),
                             style = MaterialTheme.typography.bodySmall, color = MaterialTheme.colorScheme.onSurfaceVariant)
                        Row(verticalAlignment = Alignment.CenterVertically) {
                            OutlinedTextField(value = manualAddress, onValueChange = { manualAddress = it }, singleLine = true,
                                              label = tr("IP adresi veya IP:port"), modifier = Modifier.weight(1f))
                            Spacer(modifier = Modifier.width(8.dp))
                            Button(onClick = { app.pairAddress(manualAddress) }, enabled = manualAddress.isNotBlank()) { Text(tr("Eşleştir")) }
                        }
                    }
                }
            } else {
                TextButton(onClick = { pairByAddress = true }) { Text(tr("Cihaz görünmüyor mu? IP adresiyle eşleştir")) }
            }
        }
        // No network in common: the phone opens its own, a computer joins it.
        if (isDesktop()) {
            if (app.canJoinPhoneNetwork()) item { JoinPhoneNetworkCard(app) }
        } else {
            item { PhoneNetworkCard(app) }
        }
    }

    if (replyTo.key.isNotEmpty()) {
        AlertDialog(
            onDismissRequest = { replyTo = PhoneNotification(); replyText = "" },
            title = { Text(trf("{} yanıtla", replyTo.title)) },
            text = {
                Column(verticalArrangement = Arrangement.spacedBy(8.dp)) {
                    Text(replyTo.text, style = MaterialTheme.typography.bodySmall, maxLines = 3, overflow = TextOverflow.Ellipsis)
                    OutlinedTextField(value = replyText, onValueChange = { replyText = it }, modifier = Modifier.fillMaxWidth(), label = tr("Yanıt"))
                }
            },
            confirmButton = {
                TextButton(onClick = { app.replyPhoneNotification(replyTo, replyText); replyTo = PhoneNotification(); replyText = "" }) { Text(tr("Gönder")) }
            },
            dismissButton = { TextButton(onClick = { replyTo = PhoneNotification(); replyText = "" }) { Text(tr("Vazgeç")) } },
        )
    }

    if (settingsFor.isNotEmpty()) {
        key(settingsFor) { DeviceSettingsDialog(app, settingsFor, onDone = { settingsFor = "" }) }
    }
    if (forgetting.isNotEmpty()) {
        AlertDialog(
            onDismissRequest = { forgetting = "" },
            title = { Text(trf("{} unutulsun mu?", app.peerName(forgetting))) },
            text = { Text(tr("Tekrar dosya paylaşmak için yeniden eşleşmeniz gerekecek.")) },
            confirmButton = { TextButton(onClick = { app.forget(forgetting); forgetting = "" }) { Text(tr("Unut")) } },
            dismissButton = { TextButton(onClick = { forgetting = "" }) { Text(tr("Vazgeç")) } },
        )
    }
}

// Permissions this device still needs for what it can share (the phone's, mostly).
@Kompozable
fun missingPermissions(app: App): Int {
    var n = 0
    if (app.canShareNotifications() && !app.notificationAccess()) n++
    if (app.canShareSms() && !app.smsAccess()) n++
    if (app.canShareCalls() && !app.callAccess()) n++
    if (app.canShareScreen() && !app.screenControl()) n++
    return n
}

@Kompozable
fun PhoneNotificationCard(n: PhoneNotification, peerName: String, onDismiss: () -> Unit, onReply: () -> Unit) {
    val cs = MaterialTheme.colorScheme
    Card(modifier = Modifier.fillMaxWidth()) {
        Column(modifier = Modifier.fillMaxWidth().padding(16.dp, 12.dp)) {
            Text("${n.app} · $peerName · ${clockTime(n.time)}", style = MaterialTheme.typography.labelMedium, color = cs.primary)
            if (n.title.isNotEmpty()) Text(n.title, style = MaterialTheme.typography.titleSmall)
            if (n.text.isNotEmpty()) Text(n.text, style = MaterialTheme.typography.bodyMedium, color = cs.onSurfaceVariant, maxLines = 4, overflow = TextOverflow.Ellipsis)
            Row(modifier = Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.End) {
                if (n.canReply) TextButton(onClick = onReply) { Text(tr("Yanıtla")) }
                TextButton(onClick = onDismiss) { Text(tr("Kapat")) }
            }
        }
    }
}

@Kompozable
fun PairedPeerCard(
    peer: Peer,
    onSendFiles: () -> Unit,
    onDropFiles: (List<String>, List<String>) -> Unit,
    onSendClipboard: () -> Unit,
    onForget: () -> Unit,
    onShowScreen: () -> Unit,
    onControl: () -> Unit,
    onRemote: () -> Unit,
    onTrust: (Boolean) -> Unit,
    onRename: (String) -> Unit,
    onSettings: () -> Unit,
    battery: PhoneBattery,
    onFind: (Boolean) -> Unit,
) {
    var dragging by remember { mutableStateOf(false) }
    var renaming by remember { mutableStateOf(false) }
    var newName by remember { mutableStateOf("") }
    val nameFocus = remember { FocusRequester() }
    LaunchedEffect(renaming) { if (renaming) nameFocus.requestFocus() }
    val cs = MaterialTheme.colorScheme
    val status = when {
        dragging -> tr("Göndermek için bırakın")
        !peer.online -> if (peer.autoAccept) tr("Çevrimdışı · Güvenilir") else tr("Çevrimdışı")
        peer.autoAccept -> tr("Çevrimiçi · Güvenilir")
        isDesktop() -> tr("Çevrimiçi · dosyaları buraya sürükleyin")
        else -> tr("Çevrimiçi")
    }
    var confirmTrust by remember { mutableStateOf(false) }
    val drop = Modifier.dragAndDropTarget(
        shouldStartDragAndDrop = { e -> carriesFiles(e) },
        target = DragAndDropTarget(
            onDrop = { e ->
                dragging = false
                onDropFiles(droppedFiles(e), droppedUris(e))
                true
            },
            onEntered = { dragging = true },
            onExited = { dragging = false },
            onEnded = { dragging = false },
        ),
    )
    var menu by remember { mutableStateOf(false) }
    OutlinedCard(
        modifier = drop.fillMaxWidth(),
        colors = CardDefaults.outlinedCardColors(containerColor = if (dragging) cs.secondaryContainer else cs.surface),
    ) {
        Column(modifier = Modifier.fillMaxWidth().padding(start = 16.dp, top = 12.dp, end = 4.dp, bottom = 12.dp)) {
            Row(modifier = Modifier.fillMaxWidth(), verticalAlignment = Alignment.CenterVertically) {
                Box {
                    Icon(AppIcons.forPlatform(peer.platform), contentDescription = null, modifier = Modifier.size(32.dp))
                    Box(modifier = Modifier.align(Alignment.TopEnd)) { OnlineDot(peer.online) }
                }
                Spacer(modifier = Modifier.width(16.dp))
                Column(modifier = Modifier.weight(1f)) {
                    // The name, and its pencil: a field in its place to rename it (✔ keeps, × leaves it).
                    if (renaming) {
                        Row(verticalAlignment = Alignment.CenterVertically) {
                            // (compact: the name's own size, in a thin outline)
                            BasicTextField(value = newName, onValueChange = { newName = it }, singleLine = true, maxLines = 1,
                                           textStyle = TextStyle(font = MaterialTheme.typography.titleMedium, color = cs.onSurface),
                                           modifier = Modifier.weight(1f, false).widthIn(120.dp, 280.dp).focusRequester(nameFocus),
                                           onSubmit = {
                                               if (newName.isNotBlank()) onRename(newName.trim())
                                               renaming = false
                                           },
                                           decorator = { innerTextField ->
                                               Box(modifier = Modifier.border(1.dp, cs.primary, RoundedCornerShape(6.dp)).padding(8.dp, 3.dp)) {
                                                   innerTextField()
                                               }
                                           })
                            Tip(tr("Vazgeç")) { IconButton(onClick = { renaming = false }, modifier = Modifier.size(32.dp)) {
                                Icon(Icons.Filled.Close, contentDescription = tr("Vazgeç"), modifier = Modifier.size(18.dp))
                            } }
                            Tip(tr("Kaydet")) { IconButton(onClick = {
                                onRename(newName.trim())
                                renaming = false
                            }, enabled = newName.isNotBlank(), modifier = Modifier.size(32.dp)) {
                                Icon(Icons.Filled.Check, contentDescription = tr("Kaydet"), tint = cs.primary, modifier = Modifier.size(18.dp))
                            } }
                        }
                    } else {
                        Row(verticalAlignment = Alignment.CenterVertically) {
                            Text(peer.name, style = MaterialTheme.typography.titleMedium, maxLines = 1, overflow = TextOverflow.Ellipsis,
                                 modifier = Modifier.weight(1f, false))
                            Tip(tr("Yeniden adlandır")) { IconButton(onClick = {
                                newName = peer.name
                                renaming = true
                            }, modifier = Modifier.size(32.dp)) {
                                Icon(Icons.Filled.Edit, contentDescription = tr("Yeniden adlandır"), modifier = Modifier.size(16.dp), tint = cs.onSurfaceVariant)
                            } }
                        }
                    }
                    if (peer.name != peer.deviceName && peer.deviceName.isNotEmpty() && !renaming) {
                        Text(trf("Kendi adı: {}", peer.deviceName), style = MaterialTheme.typography.bodySmall, color = cs.onSurfaceVariant,
                             maxLines = 1, overflow = TextOverflow.Ellipsis)
                    }
                    Text(status, style = MaterialTheme.typography.bodyMedium, color = cs.onSurfaceVariant)
                    if (peer.online && battery.level >= 0) BatteryLine(battery)
                }
                Tip(tr("Güvenilir: geri al")) { IconButton(onClick = { if (peer.autoAccept) onTrust(false) else confirmTrust = true }) {
                    if (peer.autoAccept) Icon(AppIcons.VerifiedUser, contentDescription = tr("Güvenilir: geri al"), tint = cs.primary)
                    else Icon(AppIcons.Shield, contentDescription = tr("Güvenilir yap"), tint = cs.onSurfaceVariant)
                } }
                Box {
                    Tip(tr("Diğer")) { IconButton(onClick = { menu = true }) { Icon(Icons.Filled.MoreVert, contentDescription = tr("Diğer")) } }
                    DropdownMenu(expanded = menu, onDismissRequest = { menu = false }) {
                        DropdownMenuItem(
                            text = { Text(tr("Cihaz ayarları")) },
                            onClick = {
                                menu = false
                                onSettings()
                            },
                            leadingIcon = { Icon(Icons.Filled.Settings, contentDescription = null) })
                        DropdownMenuItem(
                            text = { Text(tr("Cihazı unut")) },
                            onClick = {
                                menu = false
                                onForget()
                            },
                            leadingIcon = { Icon(Icons.Filled.Delete, contentDescription = null) })
                    }
                }
            }
            Spacer(modifier = Modifier.height(8.dp))
            FlowRow(horizontalArrangement = Arrangement.spacedBy(8.dp), modifier = Modifier.padding(start = 48.dp, end = 12.dp)) {
                AssistChip(onClick = onSendFiles, enabled = peer.online, label = { Text(tr("Dosya gönder")) },
                           leadingIcon = { Icon(AppIcons.UploadFile, contentDescription = null, modifier = Modifier.size(18.dp)) })
                AssistChip(onClick = onSendClipboard, enabled = peer.online, label = { Text(tr("Pano")) },
                           leadingIcon = { Icon(AppIcons.ContentPaste, contentDescription = null, modifier = Modifier.size(18.dp)) })
                if (isDesktop() && peer.platform == "android") {
                    AssistChip(onClick = onShowScreen, enabled = peer.online, label = { Text(tr("Ekranı göster")) },
                               leadingIcon = { Icon(AppIcons.Smartphone, contentDescription = null, modifier = Modifier.size(18.dp)) })
                    AssistChip(onClick = { onFind(!battery.ringing) }, enabled = peer.online,
                               label = { Text(if (battery.ringing) tr("Çalmayı durdur") else tr("Telefonu bul")) },
                               leadingIcon = { Icon(AppIcons.PhonelinkRing, contentDescription = null, modifier = Modifier.size(18.dp)) })
                }
                if (!isDesktop() && peer.platform != "android") {
                    AssistChip(onClick = onControl, enabled = peer.online, label = { Text(tr("Kontrol et")) },
                               leadingIcon = { Icon(AppIcons.Computer, contentDescription = null, modifier = Modifier.size(18.dp)) })
                    AssistChip(onClick = onRemote, enabled = peer.online, label = { Text(tr("Kumanda")) },
                               leadingIcon = { Icon(AppIcons.Gamepad, contentDescription = null, modifier = Modifier.size(18.dp)) })
                }
            }
        }
    }
    if (confirmTrust) {
        AlertDialog(
            onDismissRequest = { confirmTrust = false },
            icon = { Icon(AppIcons.VerifiedUser, contentDescription = null) },
            title = { Text(trf("{} güvenilir olsun mu?", peer.name)) },
            text = {
                Text(tr("Bu cihazdan gelen dosyalar sorulmadan kaydedilir, bilgisayarı kontrol etme istekleri sorulmadan kabul edilir ve kopyaladığınız metinler ona otomatik gider. Kalkan simgesine yeniden dokunarak istediğiniz zaman geri alabilirsiniz."))
            },
            confirmButton = { TextButton(onClick = { confirmTrust = false; onTrust(true) }) { Text(tr("Güvenilir yap")) } },
            dismissButton = { TextButton(onClick = { confirmTrust = false }) { Text(tr("Vazgeç")) } },
        )
    }
}

fun platformName(platform: String): String = when (platform) {
    "android" -> "Android"
    "linux" -> "Linux"
    "windows" -> "Windows"
    "macos" -> "macOS"
    else -> platform
}

// No paired device yet: what pairing gives and how to start.
@Kompozable
fun NoPairedDevices() {
    val cs = MaterialTheme.colorScheme
    Card(colors = CardDefaults.cardColors(containerColor = cs.surfaceVariant), modifier = Modifier.fillMaxWidth()) {
        Row(modifier = Modifier.fillMaxWidth().padding(16.dp), verticalAlignment = Alignment.CenterVertically) {
            Icon(AppIcons.Devices, contentDescription = null, modifier = Modifier.size(36.dp), tint = cs.primary)
            Spacer(modifier = Modifier.width(16.dp))
            Column(modifier = Modifier.weight(1f)) {
                Text(tr("Henüz eşleşmiş cihaz yok"), style = MaterialTheme.typography.titleSmall)
                Text(tr("Diğer cihazda da AirLink'i açın; aşağıda görününce Eşleş'e basıp iki ekrandaki kodu karşılaştırın."),
                     style = MaterialTheme.typography.bodyMedium, color = cs.onSurfaceVariant)
            }
        }
    }
}

@Kompozable
fun NearbyPeerCard(peer: Peer, onPair: () -> Unit) {
    OutlinedCard(modifier = Modifier.fillMaxWidth()) {
        Row(modifier = Modifier.fillMaxWidth().padding(16.dp, 12.dp), verticalAlignment = Alignment.CenterVertically) {
            Icon(AppIcons.forPlatform(peer.platform), contentDescription = null, tint = MaterialTheme.colorScheme.primary)
            Spacer(modifier = Modifier.width(16.dp))
            Column(modifier = Modifier.weight(1f)) {
                Text(peer.name, style = MaterialTheme.typography.titleMedium)
                Text("${platformName(peer.platform)} · ${shortId(peer.id)}", style = MaterialTheme.typography.bodyMedium,
                     color = MaterialTheme.colorScheme.onSurfaceVariant)
            }
            FilledTonalButton(onClick = onPair) {
                Icon(AppIcons.Link, contentDescription = null, modifier = Modifier.size(18.dp))
                Spacer(modifier = Modifier.width(8.dp))
                Text(tr("Eşleş"))
            }
        }
    }
}

@Kompozable
fun TransferRow(t: Transfer, peerName: String, onCancel: () -> Unit) {
    val cs = MaterialTheme.colorScheme
    val title = if (t.incoming) trf("{} → bu cihaz", peerName) else trf("Bu cihaz → {}", peerName)
    val status = when {
        t.error == tr("İptal edildi") || t.error == tr("Karşı cihaz iptal etti") -> t.error
        t.error.isNotEmpty() -> trf("Hata: {}", t.error)
        t.completed -> trf("Tamamlandı · {}", humanSize(t.total))
        t.waiting -> trf("Karşı tarafın onayı bekleniyor… ({})", humanSize(t.total))
        else -> "${humanSize(t.done)} / ${humanSize(t.total)}"
    }
    val icon = when {
        t.error.isNotEmpty() -> AppIcons.Error
        t.completed -> Icons.Filled.CheckCircle
        t.incoming -> AppIcons.Download
        else -> AppIcons.Upload
    }
    val tint = when {
        t.error.isNotEmpty() -> cs.error
        t.completed -> Color(0xFF2E7D32)
        else -> cs.primary
    }
    Card {
        Row(modifier = Modifier.fillMaxWidth().padding(16.dp, 12.dp), verticalAlignment = Alignment.CenterVertically) {
            Icon(icon, contentDescription = null, tint = tint)
            Spacer(modifier = Modifier.width(16.dp))
            Column(modifier = Modifier.weight(1f)) {
                Text(title, style = MaterialTheme.typography.titleSmall)
                if (t.active()) {
                    Spacer(modifier = Modifier.height(6.dp))
                    if (t.waiting) {
                        LinearProgressIndicator(modifier = Modifier.fillMaxWidth())
                    } else {
                        LinearProgressIndicator(progress = { t.fraction() }, modifier = Modifier.fillMaxWidth())
                    }
                }
                Spacer(modifier = Modifier.height(4.dp))
                Text(status, style = MaterialTheme.typography.bodySmall, color = cs.onSurfaceVariant, maxLines = 2)
            }
            if (t.active()) {
                Spacer(modifier = Modifier.width(8.dp))
                Tip(tr("Aktarımı iptal et")) { IconButton(onClick = onCancel) { Icon(Icons.Filled.Close, contentDescription = tr("Aktarımı iptal et")) } }
            }
        }
    }
}

@Kompozable
fun PairingCode(code: String, hint: String) {
    Column(horizontalAlignment = Alignment.CenterHorizontally, modifier = Modifier.fillMaxWidth()) {
        Text(spacedCode(code), style = MaterialTheme.typography.displaySmall)
        Spacer(modifier = Modifier.height(12.dp))
        Text(hint)
    }
}

// What an app asks to do (Prompt.scopes), and which app it is.
fun appAccessText(prompt: Prompt): String {
    var out = tr("Bu uygulama şunları yapmak istiyor:")
    for (s in prompt.scopes) {
        out += "\n• " + (if (s == "files") tr("Eşleşmiş cihazların dosyalarını, fotoğraflarını ve müziklerini görmek, almak, değiştirmek ve silmek")
                          else tr("Cihazlarınızı görmek, onlara dosya göndermek ve aktarımları izlemek"))
    }
    return out + "\n" + prompt.appId
}

@Kompozable
fun IncomingPrompt(app: App) {
    val p = app.prompt()
    if (p != null) {
        val prompt = p!!
        if (prompt.isApp) {
            AlertDialog(
                onDismissRequest = {},
                icon = { Icon(AppIcons.Apps, contentDescription = null) },
                title = { Text(trf("{} AirLink'i kullanmak istiyor", prompt.peerName)) },
                text = { Text(appAccessText(prompt)) },
                confirmButton = { TextButton(onClick = { app.respond(prompt.requestId, true) }) { Text(tr("İzin ver")) } },
                dismissButton = { TextButton(onClick = { app.respond(prompt.requestId, false) }) { Text(tr("Reddet")) } },
            )
        } else if (prompt.isPairing) {
            AlertDialog(
                onDismissRequest = {},
                icon = { Icon(AppIcons.Link, contentDescription = null) },
                title = { Text(trf("{} eşleşmek istiyor", prompt.peerName)) },
                text = { PairingCode(prompt.code, tr("Diğer cihazda da aynı kod görünüyorsa onaylayın.")) },
                confirmButton = { TextButton(onClick = { app.respond(prompt.requestId, true) }) { Text(tr("Kodlar aynı")) } },
                dismissButton = { TextButton(onClick = { app.respond(prompt.requestId, false) }) { Text(tr("Reddet")) } },
            )
        } else {
            AlertDialog(
                onDismissRequest = {},
                icon = { Icon(AppIcons.Download, contentDescription = null) },
                title = { Text(trf("{} dosya göndermek istiyor", prompt.peerName)) },
                text = {
                    Column {
                        Text(trf("{} dosya, toplam {}", prompt.files.size, humanSize(prompt.totalSize)))
                        Spacer(modifier = Modifier.height(8.dp))
                        for (f in prompt.files.take(8)) {
                            Text("${f.path}  ·  ${humanSize(f.size)}", style = MaterialTheme.typography.bodySmall,
                                 maxLines = 1, overflow = TextOverflow.Ellipsis)
                        }
                        if (prompt.files.size > 8) Text(trf("… ve {} dosya daha", prompt.files.size - 8), style = MaterialTheme.typography.bodySmall)
                    }
                },
                confirmButton = { TextButton(onClick = { app.respond(prompt.requestId, true) }) { Text(tr("Kabul et")) } },
                dismissButton = { TextButton(onClick = { app.respond(prompt.requestId, false) }) { Text(tr("Reddet")) } },
            )
        }
    }
}

// The phone's own Wi-Fi network, for a computer it shares no network with: opened on request; its
// name and password for the computer to join (and a Wi-Fi QR code for a tablet or another phone).
@Kompozable
fun PhoneNetworkCard(app: App) {
    val net = app.phoneNetwork()
    if (net.state == 0 || net.state == 3) {
        Column(modifier = Modifier.fillMaxWidth()) {
            if (net.state == 3) {
                Text(net.error, style = MaterialTheme.typography.bodySmall, color = MaterialTheme.colorScheme.error,
                     modifier = Modifier.padding(horizontal = 12.dp))
            }
            TextButton(onClick = { app.openPhoneNetwork() }) { Text(tr("Ortak ağ yok mu? Telefonda Wi-Fi ağı aç")) }
        }
    } else if (net.state == 1) {
        Hint(tr("Telefonun Wi-Fi ağı açılıyor…"), loading = true)
    } else {
        OutlinedCard(modifier = Modifier.fillMaxWidth()) {
            Column(modifier = Modifier.fillMaxWidth().padding(16.dp), verticalArrangement = Arrangement.spacedBy(8.dp)) {
                Text(tr("Telefonun Wi-Fi ağı açık"), style = MaterialTheme.typography.titleSmall)
                Text(tr("Bilgisayardaki AirLink'te \"Telefonun Wi-Fi ağına katıl\"ı seçip bu adı ve parolayı yazın. Bu ağda internet yok; işiniz bitince kapatın."),
                     style = MaterialTheme.typography.bodySmall, color = MaterialTheme.colorScheme.onSurfaceVariant)
                Text(tr("Ağ adı"), style = MaterialTheme.typography.labelMedium, color = MaterialTheme.colorScheme.onSurfaceVariant)
                Text(net.ssid, style = MaterialTheme.typography.titleMedium)
                Text(tr("Parola"), style = MaterialTheme.typography.labelMedium, color = MaterialTheme.colorScheme.onSurfaceVariant)
                Text(net.password, style = MaterialTheme.typography.titleMedium)
                Column(horizontalAlignment = Alignment.CenterHorizontally, modifier = Modifier.fillMaxWidth()) {
                    QrCodeImage(net.qr, 180)
                    Spacer(modifier = Modifier.height(4.dp))
                    Text(tr("Tablet ya da başka bir telefon bu kodla katılabilir."), style = MaterialTheme.typography.bodySmall,
                         color = MaterialTheme.colorScheme.onSurfaceVariant)
                }
                Row(modifier = Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.End) {
                    Button(onClick = { app.closePhoneNetwork() }) { Text(tr("Ağı kapat")) }
                }
            }
        }
    }
}

// A computer joining a phone's own Wi-Fi network (opened in AirLink on the phone) with the name and
// password the phone shows; AirLink then reaches the phone over it.
@Kompozable
fun JoinPhoneNetworkCard(app: App) {
    val join = app.joinNetwork()
    var open by remember { mutableStateOf(false) }
    var ssid by remember { mutableStateOf("") }
    var password by remember { mutableStateOf("") }
    if (!open && join.state == 0) {
        TextButton(onClick = { open = true }) { Text(tr("Ortak ağ yok mu? Telefonun Wi-Fi ağına katıl")) }
    } else {
        OutlinedCard(modifier = Modifier.fillMaxWidth()) {
            Column(modifier = Modifier.fillMaxWidth().padding(16.dp), verticalArrangement = Arrangement.spacedBy(8.dp)) {
                Text(tr("Telefonun Wi-Fi ağına katıl"), style = MaterialTheme.typography.titleSmall)
                if (join.state == 1) {
                    Hint(tr("Ağa katılınıyor…"), loading = true)
                } else if (join.state == 2) {
                    Hint(tr("Telefona bağlanılıyor…"), loading = true)
                } else if (join.state == 3) {
                    Text(tr("Bilgisayar telefonun ağına bağlı. Bu sırada internet yok; işiniz bitince ağdan ayrılın."),
                         style = MaterialTheme.typography.bodySmall, color = MaterialTheme.colorScheme.onSurfaceVariant)
                    Row(modifier = Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.End) {
                        Button(onClick = { app.leavePhoneNetwork(); open = false }) { Text(tr("Ağdan ayrıl")) }
                    }
                } else {
                    Text(tr("Telefondaki AirLink'te \"Telefonda Wi-Fi ağı aç\"a dokunun ve gösterilen adı ve parolayı buraya yazın. Bilgisayar bu sırada kendi ağından ayrılır."),
                         style = MaterialTheme.typography.bodySmall, color = MaterialTheme.colorScheme.onSurfaceVariant)
                    if (join.state == 4) {
                        Text(join.error, style = MaterialTheme.typography.bodySmall, color = MaterialTheme.colorScheme.error)
                    }
                    OutlinedTextField(value = ssid, onValueChange = { ssid = it }, singleLine = true,
                                      label = tr("Ağ adı"), modifier = Modifier.fillMaxWidth())
                    OutlinedTextField(value = password, onValueChange = { password = it }, singleLine = true,
                                      label = tr("Parola"), modifier = Modifier.fillMaxWidth())
                    Row(modifier = Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.End) {
                        TextButton(onClick = { open = false; if (join.state == 4) app.leavePhoneNetwork() }) { Text(tr("Vazgeç")) }
                        Spacer(modifier = Modifier.width(8.dp))
                        Button(onClick = { app.joinPhoneNetwork(ssid.trim(), password) },
                               enabled = ssid.isNotBlank() && password.length >= 8) { Text(tr("Katıl")) }
                    }
                }
            }
        }
    }
}

// The pairing QR code: the phone's camera reads it and opens AirLink, which pairs with this
// computer (the code then compared on both, as for any pairing). Closes as a pairing starts.
@Kompozable
fun PairQrDialog(app: App, onDismiss: () -> Unit) {
    val link = remember { app.pairLink() }
    val asked = app.prompt()
    LaunchedEffect(asked != null) {
        if (asked != null) onDismiss()
    }
    AlertDialog(
        onDismissRequest = onDismiss,
        icon = { Icon(AppIcons.QrCode, contentDescription = null) },
        title = { Text(tr("QR koduyla eşleştir")) },
        text = {
            Column(horizontalAlignment = Alignment.CenterHorizontally, modifier = Modifier.fillMaxWidth()) {
                if (link.isEmpty()) {
                    Text(tr("Bu bilgisayar bir ağa bağlı değil."))
                } else {
                    QrCodeImage(link, 240)
                    Spacer(modifier = Modifier.height(12.dp))
                    Text(tr("Telefonun kamerasıyla bu kodu okutun; AirLink açılıp bu bilgisayarla eşleşir. İki cihazda da aynı kodu onaylayın."),
                         style = MaterialTheme.typography.bodyMedium)
                }
            }
        },
        confirmButton = { TextButton(onClick = onDismiss) { Text(tr("Kapat")) } },
    )
}

// A QR code, dark on white with its quiet zone, `side` dp square. (Kompoz's own, when it has one:
// rememberQrCodePainter.)
@Kompozable
fun QrCodeImage(text: String, side: Int) {
    val code = remember(text) { qrCode(text) }
    Canvas(modifier = Modifier.size(side.dp).background(Color.White)) {
        if (code.size > 0) {
            val cell = size.width / (code.size + 8)
            for (y in 0 until code.size) {
                for (x in 0 until code.size) {
                    if (code.at(x, y)) drawRect(Color.Black, topLeft = Offset((x + 4) * cell, (y + 4) * cell), size = Size(cell + 0.5f, cell + 0.5f))
                }
            }
        }
    }
}

@Kompozable
fun OutgoingPairingDialog(app: App) {
    val o = app.outgoing()
    if (o != null) {
        val pairing = o!!
        AlertDialog(
            onDismissRequest = {},
            icon = { Icon(AppIcons.Link, contentDescription = null) },
            title = { Text(trf("{} ile eşleş", pairing.peerName)) },
            text = {
                PairingCode(pairing.code,
                    if (pairing.waitingForPeer) tr("Diğer cihazın onayı bekleniyor…") else tr("Bu kod diğer cihazda da görünüyor mu?"))
            },
            confirmButton = {
                if (!pairing.waitingForPeer) TextButton(onClick = { app.confirmOutgoing(true) }) { Text(tr("Kodlar aynı")) }
            },
            dismissButton = {
                if (!pairing.waitingForPeer) TextButton(onClick = { app.confirmOutgoing(false) }) { Text(tr("İptal")) }
            },
        )
    }
}
