// AirLink's UI. The tray panel: devices, the phone's media, messages, notifications and calls at a glance.
// The @Kompozable functions are Kotlin, turned into C++ by kompozc (one module with ui.cpp and
// the other ui_*.cpp files); the helpers they share are in ui_common.hpp.

#include "ui_common.hpp"

// What AirLink offers without its window: the devices and their quick actions, the phone's media,
// messages, notifications, calls and contacts.
@Kompozable
fun TrayPanel(app: App, onOpenApp: () -> Unit) {
    val cs = MaterialTheme.colorScheme
    val clip = clipboard()
    val text = clipboardManager()
    val online = app.pairedPeers().filter { it.online }
    val phone = online.any { it.platform == "android" }
    var copied by remember { mutableStateOf(copiedFiles(clip)) }
    val drives = drivesState()
    var panelTab by remember { mutableStateOf(TRAY_NOTIFICATIONS) }
    // A call ringing or going on: the calls tab comes up, with the call's controls in it.
    val activeCall = app.activeCall()
    val incoming = app.incomingCall()
    LaunchedEffect(incoming != null, activeCall != null) {
        if (incoming != null || activeCall != null) panelTab = TRAY_CALLS
    }
    var query by remember { mutableStateOf("") }
    var replyThread by remember { mutableStateOf("") }
    var replyKey by remember { mutableStateOf("") }  // the notification being answered
    var replyText by remember { mutableStateOf("") }
    // Ctrl+V sends what is copied (files, else text) to the chosen device: the panel closes when
    // anything else is clicked, so dragging onto it can't work.
    var chosen by remember { mutableStateOf("") }
    var pasted by remember { mutableStateOf("") }
    val target = if (online.any { it.id == chosen }) chosen
                 else if (online.any { it.platform == "android" }) online.first { it.platform == "android" }.id
                 else if (online.isNotEmpty()) online.first().id else ""
    val focus = remember { FocusRequester() }
    LaunchedEffect(Unit) { focus.requestFocus() }
    // Passwords in the clipboard history go as the panel closes.
    DisposableEffect(Unit) {
        onDispose { app.dropPasswords() }
    }
    LaunchedEffect(phone) {
        if (phone) {
            app.requestPhoneMedia()
            app.requestSmsThreads()
            app.requestCallLog()
        }
    }
    LaunchedEffect(Unit) {
        while (true) {
            copied = copiedFiles(clip)
            delay(1500)
        }
    }
    // The top (devices, media, the tab bar) stays while the tab's list scrolls under it. Scrolling down
    // first shrinks the device cards little by little; past the threshold they go two to a row, as
    // icon buttons, and the media card and the tab bar grow lower. Scrolling back up, once the list is
    // at its start, undoes it the same way.
    val density = LocalDensity.current.density
    val range = 96f * density
    var collapse by remember { mutableStateOf(0f) }
    var compact by remember { mutableStateOf(false) }
    val connection = remember(range) {
        object : NestedScrollConnection {
            override fun onPreScroll(available: Offset, source: NestedScrollSource): Offset {
                if (available.y >= 0f || collapse >= range) return Offset.Zero
                val next = (collapse - available.y).coerceAtMost(range)
                val used = next - collapse
                collapse = next
                if (collapse >= range) compact = true
                return Offset(0f, -used)
            }
            override fun onPostScroll(consumed: Offset, available: Offset, source: NestedScrollSource): Offset {
                if (available.y <= 0f || collapse <= 0f) return Offset.Zero
                val next = (collapse - available.y).coerceAtLeast(0f)
                val used = collapse - next
                collapse = next
                if (collapse < range * 0.8f) compact = false
                return Offset(0f, used)
            }
        }
    }
    val shrink = if (compact) 1f else (collapse / range).coerceIn(0f, 1f)
    Column(modifier = Modifier.fillMaxSize().background(cs.surfaceContainer).nestedScroll(connection)
                   .onKeyEvent { e ->
                       if (e.type != KeyEventType.KeyDown || !e.isCtrlPressed || e.isAltPressed || e.key != Key.V) false
                       else if (target.isEmpty()) {
                           pasted = tr("Gönderilecek çevrimiçi cihaz yok")
                           true
                       } else {
                           val files = copiedFiles(clip)
                           val copiedText = text.getText()
                           if (files.isNotEmpty()) {
                               app.sendFiles(target, files)
                               pasted = if (files.size == 1) trf("1 dosya {} cihazına gönderildi", app.peerName(target))
                                        else trf("{} dosya {} cihazına gönderildi", files.size, app.peerName(target))
                           } else if (copiedText.isNotEmpty()) {
                               app.sendClipboard(target, copiedText)
                               pasted = trf("Metin {} cihazının panosuna gönderildi", app.peerName(target))
                           } else {
                               pasted = tr("Panoda gönderilecek dosya ya da metin yok")
                           }
                           true
                       }
                   }
                   .focusRequester(focus)
                   .focusable()) {
    val media = app.phoneMedia()
    val notifications = app.phoneNotifications()
    val threads = app.smsThreads()
    val calls = app.callLog()
    val panelTabs = trayTabs(phone, notifications.isNotEmpty(), drives.accounts().size)
    val shownTab = if (panelTabs.contains(panelTab)) panelTab else if (panelTabs.isEmpty()) -1 else panelTabs.first()
    val tabButton by animateDpAsState(if (compact) 36.dp else 48.dp)
    val tabIcon by animateDpAsState(if (compact) 18.dp else 22.dp)
    val tabPad by animateDpAsState(if (compact) 2.dp else 4.dp)
    Column(modifier = Modifier.fillMaxWidth().padding(start = 12.dp, top = 12.dp, end = 12.dp),
           verticalArrangement = Arrangement.spacedBy(6.dp)) {
            Row(modifier = Modifier.fillMaxWidth(), verticalAlignment = Alignment.CenterVertically) {
                Column(modifier = Modifier.weight(1f)) {
                    Text("AirLink", style = MaterialTheme.typography.titleMedium)
                    Text(if (online.isEmpty()) tr("Bağlı cihaz yok") else trf("{} cihaz bağlı", online.size),
                         style = MaterialTheme.typography.bodySmall, color = cs.onSurfaceVariant)
                }
                TextButton(onClick = onOpenApp) { Text(tr("AirLink'i aç")) }
                TextButton(onClick = { exitApplication() }) { Text(tr("Çık")) }
            }
        // A file offer (or a pairing) waiting: answered here too.
        val asked = app.prompt()
        if (asked != null) TrayPrompt(app, asked!!)
        // A newer AirLink: said here too, with its button.
        val update = updatesState().info()
        if (update.status == "available" || update.status == "downloading" || update.status == "installing") {
            Row(modifier = Modifier.fillMaxWidth().background(cs.primaryContainer, RoundedCornerShape(12.dp)).padding(start = 12.dp, end = 4.dp),
                verticalAlignment = Alignment.CenterVertically) {
                Text(updateLine(update), style = MaterialTheme.typography.bodySmall, color = cs.onPrimaryContainer, modifier = Modifier.weight(1f),
                     maxLines = 1, overflow = TextOverflow.Ellipsis)
                if (update.status == "available") TextButton(onClick = { updatesState().install() }) { Text(updateAction()) }
            }
        }
        if (target.isNotEmpty() && !compact) {
            Text(if (pasted.isNotEmpty()) pasted
                 else trf("Ctrl+V: kopyaladığınız dosyalar ya da metin {} cihazına gider", app.peerName(target)),
                 style = MaterialTheme.typography.bodySmall, color = if (pasted.isNotEmpty()) cs.primary else cs.onSurfaceVariant,
                 modifier = Modifier.padding(horizontal = 4.dp))
        }
        // Devices: one under the other, shrinking as the list scrolls; past the threshold two to a row.
        if (online.isEmpty()) {
            Text(tr("Eşleşmiş cihazlarınızdan biri çevrimiçi olunca burada görünür."), style = MaterialTheme.typography.bodySmall,
                 color = cs.onSurfaceVariant, modifier = Modifier.padding(4.dp))
        } else {
            AnimatedContent(targetState = compact) { small ->
                Column(modifier = Modifier.fillMaxWidth(), verticalArrangement = Arrangement.spacedBy(6.dp)) {
                    if (small) {
                        for (pair in online.chunked(2)) {
                            Row(modifier = Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.spacedBy(6.dp)) {
                                for (peer in pair) {
                                    Box(modifier = Modifier.weight(1f)) {
                                        TrayDevice(app, peer, copied, text, peer.id == target && online.size > 1, 1f, true, onChoose = { chosen = peer.id })
                                    }
                                }
                                if (pair.size == 1) Spacer(modifier = Modifier.weight(1f))
                            }
                        }
                    } else {
                        for (peer in online) {
                            TrayDevice(app, peer, copied, text, peer.id == target && online.size > 1, shrink, false, onChoose = { chosen = peer.id })
                        }
                    }
                }
            }
        }
        // Media
        if (media.active && phone) TrayMedia(app, media, compact)
        // The rest, one tab at a time: its icon buttons here, its list below.
        if (panelTabs.isNotEmpty()) {
            Row(modifier = Modifier.fillMaxWidth().padding(top = 6.dp).background(cs.surfaceContainerHigh, RoundedCornerShape(24.dp)).padding(tabPad),
                horizontalArrangement = Arrangement.SpaceEvenly, verticalAlignment = Alignment.CenterVertically) {
                for (t in panelTabs) {
                    val selected = t == shownTab
                    Tip(trayTabTitle(t, drives.accounts())) { IconButton(onClick = { panelTab = t },
                               modifier = Modifier.size(tabButton).clip(CircleShape).background(if (selected) cs.secondaryContainer else Color.Transparent)) {
                        if (t >= TRAY_DRIVE) ProviderLogo(drives.accounts()[t - TRAY_DRIVE].provider, tabIcon.toInt())
                        else Icon(trayTabIcon(t), contentDescription = trayTabTitle(t, drives.accounts()), modifier = Modifier.size(tabIcon),
                                  tint = if (selected) cs.onSecondaryContainer else cs.onSurfaceVariant)
                    } }
                }
            }
        }
    }
    LazyColumn(modifier = Modifier.fillMaxWidth().weight(1f),
               contentPadding = PaddingValues(start = 12.dp, top = 6.dp, end = 12.dp, bottom = 12.dp),
               verticalArrangement = Arrangement.spacedBy(6.dp)) {
        if (panelTabs.isNotEmpty()) {
            item {
                Row(modifier = Modifier.fillMaxWidth(), verticalAlignment = Alignment.CenterVertically) {
                    Box(modifier = Modifier.weight(1f)) {
                        TraySection(if (shownTab == TRAY_CALLS && incoming != null) tr("Gelen arama")
                                    else if (shownTab == TRAY_CALLS && activeCall != null) tr("Süren arama")
                                    else trayTabTitle(shownTab, drives.accounts()))
                    }
                    // The notifications: all of them dismissed at once (on the phone too).
                    if (shownTab == TRAY_NOTIFICATIONS && notifications.isNotEmpty()) {
                        Tip(tr("Tümünü temizle")) { IconButton(onClick = { app.dismissAllPhoneNotifications() }, modifier = Modifier.size(32.dp)) {
                            Icon(AppIcons.ClearAll, contentDescription = tr("Tümünü temizle"), modifier = Modifier.size(20.dp), tint = cs.primary)
                        } }
                    }
                }
            }
        }
        // Notifications
        if (shownTab == TRAY_NOTIFICATIONS) {
            if (notifications.isEmpty()) item { TrayEmpty(tr("Telefonda bildirim yok")) }
            items(notifications.take(8)) { n ->
                // A message's notification that takes a reply (any app's: its own reply action): a tap
                // opens the reply field under it, as for a conversation.
                Column(modifier = Modifier.fillMaxWidth()) {
                    Row(modifier = Modifier.fillMaxWidth().clickable(enabled = n.canReply, onClick = {
                            replyKey = if (replyKey == n.key) "" else n.key
                            replyText = ""
                        }).padding(4.dp, 2.dp), verticalAlignment = Alignment.CenterVertically) {
                        Column(modifier = Modifier.weight(1f)) {
                            Text("${n.app} · ${clockTime(n.time)}", style = MaterialTheme.typography.labelSmall, color = cs.primary)
                            Text(if (n.title.isEmpty()) n.text else n.title, style = MaterialTheme.typography.labelLarge, maxLines = 1,
                                 overflow = TextOverflow.Ellipsis)
                            if (n.title.isNotEmpty() && n.text.isNotEmpty()) {
                                Text(n.text, style = MaterialTheme.typography.bodySmall, color = cs.onSurfaceVariant, maxLines = 2,
                                     overflow = TextOverflow.Ellipsis)
                            }
                        }
                        Tip(tr("Kapat")) { IconButton(onClick = { app.dismissPhoneNotification(n) }) { Icon(Icons.Filled.Close, contentDescription = tr("Kapat")) } }
                    }
                    if (n.canReply && replyKey == n.key) {
                        Row(verticalAlignment = Alignment.CenterVertically) {
                            OutlinedTextField(value = replyText, onValueChange = { replyText = it }, singleLine = true, label = tr("Yanıt"),
                                              modifier = Modifier.weight(1f))
                            Tip(tr("Gönder")) { IconButton(onClick = {
                                    app.replyPhoneNotification(n, replyText)
                                    replyKey = ""
                                    replyText = ""
                                }, enabled = replyText.isNotBlank()) { Icon(Icons.Filled.Send, contentDescription = tr("Gönder")) } }
                        }
                    }
                }
            }
        }
        // Messages
        if (shownTab == TRAY_MESSAGES) {
            if (threads.isEmpty()) item { TrayEmpty(tr("Mesaj yok")) }
            items(threads.take(8)) { t ->
                Column(modifier = Modifier.fillMaxWidth()) {
                    Row(modifier = Modifier.fillMaxWidth().clickable(onClick = {
                            replyThread = if (replyThread == t.address) "" else t.address
                            replyText = ""
                        }).padding(4.dp, 4.dp), verticalAlignment = Alignment.CenterVertically) {
                        CallAvatar(t.title(), 32)
                        Spacer(modifier = Modifier.width(10.dp))
                        Column(modifier = Modifier.weight(1f)) {
                            Text(t.title(), style = MaterialTheme.typography.labelLarge, maxLines = 1, overflow = TextOverflow.Ellipsis)
                            Text(t.snippet, style = MaterialTheme.typography.bodySmall, color = cs.onSurfaceVariant, maxLines = 1,
                                 overflow = TextOverflow.Ellipsis)
                        }
                        Text(clockTime(t.date), style = MaterialTheme.typography.labelSmall, color = cs.onSurfaceVariant)
                    }
                    if (replyThread == t.address) {
                        Row(verticalAlignment = Alignment.CenterVertically) {
                            OutlinedTextField(value = replyText, onValueChange = { replyText = it }, singleLine = true, label = tr("Yanıt"),
                                              modifier = Modifier.weight(1f))
                            Tip(tr("Gönder")) { IconButton(onClick = {
                                    app.sendSms(t.address, replyText)
                                    replyThread = ""
                                    replyText = ""
                                }, enabled = replyText.isNotBlank()) { Icon(Icons.Filled.Send, contentDescription = tr("Gönder")) } }
                        }
                    }
                }
            }
        }
        // Calls
        if (shownTab == TRAY_CALLS && incoming != null) {
            item { TrayIncomingCall(app, incoming!!) }
        } else if (shownTab == TRAY_CALLS && activeCall != null) {
            item { TrayCall(app, activeCall!!) }
        } else if (shownTab == TRAY_CALLS) {
            if (calls.isEmpty()) item { TrayEmpty(tr("Çağrı yok")) }
            items(calls.take(8)) { c ->
                Row(modifier = Modifier.fillMaxWidth().padding(4.dp, 2.dp), verticalAlignment = Alignment.CenterVertically) {
                    CallAvatar(c.title(), 32)
                    Spacer(modifier = Modifier.width(10.dp))
                    Column(modifier = Modifier.weight(1f)) {
                        Text(c.title(), style = MaterialTheme.typography.labelLarge, maxLines = 1, overflow = TextOverflow.Ellipsis,
                             color = if (c.type == "missed") cs.error else cs.onSurface)
                        Text("${callTypeLabel(c.type)} · ${clockTime(c.date)}", style = MaterialTheme.typography.bodySmall,
                             color = cs.onSurfaceVariant)
                    }
                    Tip(tr("Ara")) { IconButton(onClick = { app.dial(c.number) }) { Icon(AppIcons.Phone, contentDescription = tr("Ara")) } }
                }
            }
        }
        // Contacts
        if (shownTab == TRAY_CONTACTS) {
            item {
                OutlinedTextField(value = query, onValueChange = {
                        query = it
                        if (it.length >= 2) app.searchContacts(it)
                    }, singleLine = true, label = tr("Kişi ya da numara ara"), modifier = Modifier.fillMaxWidth())
            }
            if (query.length >= 2) {
                items(app.contactResults().take(5)) { c ->
                    Row(modifier = Modifier.fillMaxWidth().padding(4.dp, 2.dp), verticalAlignment = Alignment.CenterVertically) {
                        CallAvatar(c.name, 32)
                        Spacer(modifier = Modifier.width(10.dp))
                        Column(modifier = Modifier.weight(1f)) {
                            Text(c.name, style = MaterialTheme.typography.labelLarge, maxLines = 1, overflow = TextOverflow.Ellipsis)
                            Text(if (c.label.isEmpty()) c.number else "${c.label} · ${c.number}", style = MaterialTheme.typography.bodySmall,
                                 color = cs.onSurfaceVariant)
                        }
                        Tip(tr("Ara")) { IconButton(onClick = { app.dial(c.number) }) { Icon(AppIcons.Phone, contentDescription = tr("Ara")) } }
                        Tip(tr("Mesaj")) { IconButton(onClick = { replyThread = c.number; replyText = "" }) { Icon(AppIcons.Sms, contentDescription = tr("Mesaj")) } }
                    }
                    if (replyThread == c.number) {
                        Row(verticalAlignment = Alignment.CenterVertically) {
                            OutlinedTextField(value = replyText, onValueChange = { replyText = it }, singleLine = true, label = tr("Mesaj"),
                                              modifier = Modifier.weight(1f))
                            Tip(tr("Gönder")) { IconButton(onClick = {
                                    app.sendSms(c.number, replyText)
                                    replyThread = ""
                                    replyText = ""
                                }, enabled = replyText.isNotBlank()) { Icon(Icons.Filled.Send, contentDescription = tr("Gönder")) } }
                        }
                    }
                }
                if (query.any { it.isDigit() }) {
                    item {
                        TextButton(onClick = { app.dial(query) }) { Text(trf("{} numarasını ara", query)) }
                    }
                }
            }
        }
        // A cloud drive: its space, what goes on, the latest of its history, and an upload.
        if (shownTab >= TRAY_DRIVE) {
            val account = drives.accounts()[shownTab - TRAY_DRIVE]
            item { TrayDrive(drives, account) }
            items(drives.jobs().filter { it.accountId == account.id }.take(3)) { j -> CloudJobRow(drives, j) }
            items(drives.history(account.id).take(5)) { r ->
                Row(modifier = Modifier.fillMaxWidth().padding(4.dp, 2.dp), verticalAlignment = Alignment.CenterVertically) {
                    Icon(if (r.upload) AppIcons.Upload else AppIcons.Download, contentDescription = null,
                         tint = if (r.error.isEmpty()) cs.primary else cs.error, modifier = Modifier.size(20.dp))
                    Spacer(modifier = Modifier.width(10.dp))
                    Column(modifier = Modifier.weight(1f)) {
                        Text(r.name, style = MaterialTheme.typography.labelLarge, maxLines = 1, overflow = TextOverflow.Ellipsis)
                        Text(cloudRecordLine(r, app.peerName(r.sendTo)), style = MaterialTheme.typography.bodySmall,
                             color = cs.onSurfaceVariant, maxLines = 1, overflow = TextOverflow.Ellipsis)
                    }
                    if (!r.upload && r.sendTo.isEmpty() && r.error.isEmpty()) {
                        Tip(tr("Aç")) { IconButton(onClick = { openFile(r.path) }) { Icon(AppIcons.OpenInNew, contentDescription = tr("Aç")) } }
                    }
                }
            }
        }
    }
    }
}

// The call screen made small for the panel: who and how long, the controls in a row, hang up.
@Kompozable
fun TrayCall(app: App, call: ActiveCall) {
    val cs = MaterialTheme.colorScheme
    var now by remember { mutableStateOf(nowMs()) }
    var keypad by remember { mutableStateOf(false) }
    var typed by remember { mutableStateOf("") }
    var routes by remember { mutableStateOf(false) }
    LaunchedEffect(call.since) {
        while (true) {
            now = nowMs()
            delay(1000)
        }
    }
    Card(modifier = Modifier.fillMaxWidth(), colors = CardDefaults.cardColors(containerColor = cs.surface)) {
        Column(modifier = Modifier.fillMaxWidth().padding(12.dp), horizontalAlignment = Alignment.CenterHorizontally) {
            Row(modifier = Modifier.fillMaxWidth(), verticalAlignment = Alignment.CenterVertically) {
                CallAvatar(call.title(), 48)
                Spacer(modifier = Modifier.width(12.dp))
                Column(modifier = Modifier.weight(1f)) {
                    Text(call.title(), style = MaterialTheme.typography.titleMedium, maxLines = 1, overflow = TextOverflow.Ellipsis)
                    if (call.name.isNotEmpty() && call.number.isNotEmpty()) {
                        Text(call.number, style = MaterialTheme.typography.bodySmall, color = cs.onSurfaceVariant, maxLines = 1)
                    }
                    Text(if (call.state == "dialing") tr("Aranıyor…") else "${callStateLabel(call)} · ${elapsed(call.since, now)}",
                         style = MaterialTheme.typography.labelLarge, color = if (call.held) cs.tertiary else cs.primary)
                }
                Box(modifier = Modifier.size(48.dp).background(cs.error, CircleShape).clickable(onClick = { app.callControl("call.hangup", "{}") }),
                    contentAlignment = Alignment.Center) {
                    Icon(AppIcons.CallEnd, contentDescription = tr("Aramayı kapat"), tint = cs.onError, modifier = Modifier.size(24.dp))
                }
            }
            Text(if (app.callAudioOn()) app.callAudioStatus() else trf("Ses: {} (telefon)", routeLabel(call.route)),
                 style = MaterialTheme.typography.bodySmall, color = cs.onSurfaceVariant, maxLines = 1, overflow = TextOverflow.Ellipsis,
                 modifier = Modifier.fillMaxWidth().padding(top = 6.dp, bottom = 10.dp))
            if (keypad) {
                Text(if (typed.isEmpty()) " " else typed, style = MaterialTheme.typography.titleLarge)
                Spacer(modifier = Modifier.height(6.dp))
                for (row in keypadRows()) {
                    Row(horizontalArrangement = Arrangement.spacedBy(12.dp)) {
                        for (key in row) {
                            Box(modifier = Modifier.clickable(onClick = {
                                    typed = typed + key
                                    app.callControl("call.dtmf", "{\"digit\":\"" + key + "\"}")
                                }).size(44.dp).background(cs.surfaceVariant, CircleShape),
                                contentAlignment = Alignment.Center) {
                                Text(key, style = MaterialTheme.typography.titleMedium)
                            }
                        }
                    }
                    Spacer(modifier = Modifier.height(8.dp))
                }
                TextButton(onClick = { keypad = false }) { Text(tr("Tuş takımını gizle")) }
            } else {
                Row(modifier = Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.SpaceEvenly) {
                    TrayCallAction(if (call.muted) AppIcons.MicOff else AppIcons.Mic, if (call.muted) tr("Sessizde") else tr("Sessiz"),
                                   call.muted, true, { app.callControl("call.mute", if (call.muted) "{\"on\":false}" else "{\"on\":true}") })
                    TrayCallAction(AppIcons.Dialpad, tr("Tuşlar"), false, call.fullControl, { keypad = true })
                    TrayCallAction(if (call.held) Icons.Filled.PlayArrow else Icons.Filled.Pause, if (call.held) tr("Sürdür") else tr("Beklet"),
                                   call.held, call.fullControl && call.canHold,
                                   { app.callControl("call.hold", if (call.held) "{\"on\":false}" else "{\"on\":true}") })
                    Box {
                        TrayCallAction(if (call.route == "bluetooth") AppIcons.Bluetooth else AppIcons.VolumeUp,
                                       routeLabel(call.route), call.route == "speaker", call.routes.size > 1, { routes = true })
                        DropdownMenu(expanded = routes, onDismissRequest = { routes = false }) {
                            for (r in call.routes) {
                                DropdownMenuItem(text = { Text(routeLabel(r)) },
                                                 onClick = {
                                                     routes = false
                                                     app.callControl("call.route", routeBody(r))
                                                 },
                                                 leadingIcon = { if (call.route == r) Icon(Icons.Filled.Check, contentDescription = null) })
                            }
                        }
                    }
                    TrayCallAction(AppIcons.Computer, if (app.callAudioOn()) tr("Bilgisayarda") else tr("Bilgisayar"),
                                   app.callAudioOn(), app.canBridgeCallAudio(),
                                   { if (app.callAudioOn()) app.stopCallAudio() else app.startCallAudio() })
                }
                Row(verticalAlignment = Alignment.CenterVertically, modifier = Modifier.padding(top = 4.dp)) {
                    Tip(tr("Sesi azalt")) { IconButton(onClick = { app.callControl("call.volume", "{\"delta\":-1}") }) {
                        Icon(AppIcons.VolumeDown, contentDescription = tr("Sesi azalt"))
                    } }
                    LinearProgressIndicator(progress = { if (call.volumeMax > 0) call.volume.toFloat() / call.volumeMax else 0f },
                                            modifier = Modifier.weight(1f))
                    Tip(tr("Sesi artır")) { IconButton(onClick = { app.callControl("call.volume", "{\"delta\":1}") }) {
                        Icon(AppIcons.VolumeUp, contentDescription = tr("Sesi artır"))
                    } }
                }
            }
        }
    }
}

// A small round call control with its label under it.
@Kompozable
fun TrayCallAction(icon: ImageVector, label: String, selected: Boolean, enabled: Boolean, onClick: () -> Unit) {
    val cs = MaterialTheme.colorScheme
    val container = if (selected) cs.primary else cs.surfaceVariant
    val content = if (!enabled) cs.onSurface.copy(alpha = 0.38f) else if (selected) cs.onPrimary else cs.onSurfaceVariant
    Column(modifier = Modifier.width(62.dp), horizontalAlignment = Alignment.CenterHorizontally) {
        Box(modifier = (if (enabled) Modifier.clickable(onClick = onClick) else Modifier).size(44.dp)
                           .background(if (enabled) container else cs.surfaceVariant.copy(alpha = 0.5f), CircleShape),
            contentAlignment = Alignment.Center) {
            Icon(icon, contentDescription = label, tint = content, modifier = Modifier.size(20.dp))
        }
        Spacer(modifier = Modifier.height(4.dp))
        Text(label, style = MaterialTheme.typography.labelSmall, textAlign = TextAlign.Center, maxLines = 1, overflow = TextOverflow.Ellipsis,
             color = if (enabled) cs.onSurface else cs.onSurface.copy(alpha = 0.38f))
    }
}

// A phone ringing, in the panel: who, decline, answer (here or on the phone).
@Kompozable
fun TrayIncomingCall(app: App, call: IncomingCall) {
    val cs = MaterialTheme.colorScheme
    Card(modifier = Modifier.fillMaxWidth(), colors = CardDefaults.cardColors(containerColor = cs.surface)) {
        Column(modifier = Modifier.fillMaxWidth().padding(12.dp)) {
            Row(modifier = Modifier.fillMaxWidth(), verticalAlignment = Alignment.CenterVertically) {
                CallAvatar(call.title(), 48)
                Spacer(modifier = Modifier.width(12.dp))
                Column(modifier = Modifier.weight(1f)) {
                    Text(call.title(), style = MaterialTheme.typography.titleMedium, maxLines = 1, overflow = TextOverflow.Ellipsis)
                    Text(if (call.name.isNotEmpty() && call.number.isNotEmpty()) call.number else app.peerName(call.peerId),
                         style = MaterialTheme.typography.bodySmall, color = cs.onSurfaceVariant, maxLines = 1)
                }
                Box(modifier = Modifier.size(48.dp).background(cs.error, CircleShape).clickable(onClick = { app.rejectCall() }),
                    contentAlignment = Alignment.Center) {
                    Icon(AppIcons.CallEnd, contentDescription = tr("Reddet"), tint = cs.onError, modifier = Modifier.size(24.dp))
                }
                Spacer(modifier = Modifier.width(10.dp))
                Box(modifier = Modifier.size(48.dp).background(Color(0xFF2E7D32), CircleShape).clickable(onClick = { app.answerCall() }),
                    contentAlignment = Alignment.Center) {
                    Icon(AppIcons.Phone, contentDescription = tr("Yanıtla"), tint = Color.White, modifier = Modifier.size(24.dp))
                }
            }
            if (app.canBridgeCallAudio()) {
                FilledTonalButton(onClick = { app.answerCallOnComputer() }, modifier = Modifier.fillMaxWidth().padding(top = 10.dp)) {
                    Icon(AppIcons.Computer, contentDescription = null, modifier = Modifier.size(18.dp))
                    Spacer(modifier = Modifier.width(8.dp))
                    Text(tr("Yanıtla, bilgisayardan konuş"))
                }
            }
        }
    }
}

// Previews (KOMPOZ_PREVIEW=TrayCallPreview): the panel's call card with a made-up call, and a ringing one.
@Preview(widthDp = 380, heightDp = 400)
@Kompozable
fun TrayCallPreview() {
    MaterialTheme {
        Column(modifier = Modifier.fillMaxSize().background(MaterialTheme.colorScheme.surfaceContainer).padding(12.dp),
               verticalArrangement = Arrangement.spacedBy(8.dp)) {
            TrayCall(appState(), ActiveCall(peerId = "", number = "+90 555 123 45 67", name = "Ayşe Yılmaz", state = "active",
                     canHold = true, route = "earpiece", routes = listOf("earpiece", "speaker", "bluetooth"), volume = 4, volumeMax = 7,
                     since = nowMs() - 83000, fullControl = true))
            TrayIncomingCall(appState(), IncomingCall(peerId = "", number = "+90 555 123 45 67", name = "Ayşe Yılmaz"))
        }
    }
}

@Preview(widthDp = 380, heightDp = 560)
@Kompozable
fun TrayPanelPreview() {
    MaterialTheme { TrayPanel(appState(), onOpenApp = {}) }
}

// The panel's top as the list scrolls (KOMPOZ_PREVIEW=TrayTopPreview): the device cards whole, half
// shrunk and two to a row, with the media card at both heights.
@Preview(widthDp = 380, heightDp = 620)
@Kompozable
fun TrayTopPreview() {
    val phone = Peer(id = "p", name = "Xiaomi 14 Ultra", deviceName = "", platform = "android", paired = true, online = true)
    val laptop = Peer(id = "l", name = "ThinkPad", deviceName = "", platform = "linux", paired = true, online = true)
    val media = PhoneMedia(peerId = "p", active = true, app = "Spotify", title = "Old Downtown", artist = "Camp Claude", playing = true,
                           canNext = true, canPrevious = true)
    MaterialTheme {
        Column(modifier = Modifier.fillMaxSize().background(MaterialTheme.colorScheme.surfaceContainer).padding(12.dp),
               verticalArrangement = Arrangement.spacedBy(6.dp)) {
            TrayDevice(appState(), phone, listOf(), clipboardManager(), false, 0f, false, onChoose = {})
            TrayDevice(appState(), phone, listOf(), clipboardManager(), false, 0.6f, false, onChoose = {})
            TrayMedia(appState(), media, false)
            Row(modifier = Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.spacedBy(6.dp)) {
                Box(modifier = Modifier.weight(1f)) { TrayDevice(appState(), phone, listOf(), clipboardManager(), true, 1f, true, onChoose = {}) }
                Box(modifier = Modifier.weight(1f)) { TrayDevice(appState(), laptop, listOf(), clipboardManager(), false, 1f, true, onChoose = {}) }
            }
            TrayMedia(appState(), media, true)
        }
    }
}

// What a device asks: its files (or pairing code) and the answer's buttons.
@Kompozable
fun TrayPrompt(app: App, prompt: Prompt) {
    val cs = MaterialTheme.colorScheme
    Column(modifier = Modifier.fillMaxWidth().background(cs.secondaryContainer, RoundedCornerShape(12.dp)).padding(start = 12.dp, top = 10.dp, end = 4.dp)) {
        Row(verticalAlignment = Alignment.CenterVertically) {
            Icon(if (prompt.isApp) AppIcons.Apps else if (prompt.isPairing) AppIcons.Link else AppIcons.Download, contentDescription = null, tint = cs.onSecondaryContainer)
            Spacer(modifier = Modifier.width(8.dp))
            Text(if (prompt.isApp) trf("{} AirLink'i kullanmak istiyor", prompt.peerName)
                 else if (prompt.isPairing) trf("{} eşleşmek istiyor", prompt.peerName) else trf("{} dosya göndermek istiyor", prompt.peerName),
                 style = MaterialTheme.typography.titleSmall, color = cs.onSecondaryContainer, maxLines = 1, overflow = TextOverflow.Ellipsis)
        }
        if (prompt.isApp) {
            Text(appAccessText(prompt), style = MaterialTheme.typography.bodySmall, color = cs.onSecondaryContainer, modifier = Modifier.padding(top = 4.dp))
        } else if (prompt.isPairing) {
            Text(trf("Kod: {}", spacedCode(prompt.code)), style = MaterialTheme.typography.bodyMedium, color = cs.onSecondaryContainer,
                 modifier = Modifier.padding(top = 4.dp))
        } else {
            Text(if (prompt.files.size == 1) "${prompt.files[0].path}  ·  ${humanSize(prompt.totalSize)}"
                 else trf("{} dosya, toplam {}", prompt.files.size, humanSize(prompt.totalSize)),
                 style = MaterialTheme.typography.bodySmall, color = cs.onSecondaryContainer, maxLines = 2, overflow = TextOverflow.Ellipsis,
                 modifier = Modifier.padding(top = 4.dp))
        }
        Row(modifier = Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.End) {
            TextButton(onClick = { app.respond(prompt.requestId, false) }) { Text(tr("Reddet")) }
            TextButton(onClick = { app.respond(prompt.requestId, true) }) {
                Text(if (prompt.isApp) tr("İzin ver") else if (prompt.isPairing) tr("Kodlar aynı") else tr("Kabul et"))
            }
        }
    }
}

@Kompozable
fun TraySection(title: String) {
    Text(title, style = MaterialTheme.typography.labelLarge, color = MaterialTheme.colorScheme.primary,
         modifier = Modifier.padding(start = 4.dp, top = 10.dp, bottom = 2.dp))
}

@Kompozable
fun TrayEmpty(text: String) {
    Text(text, style = MaterialTheme.typography.bodySmall, color = MaterialTheme.colorScheme.onSurfaceVariant,
         modifier = Modifier.padding(4.dp, 8.dp))
}

// A drive's tab head: the account, its space and an upload button.
@Kompozable
fun TrayDrive(drives: Drives, account: CloudAccount) {
    val cs = MaterialTheme.colorScheme
    LaunchedEffect(account.id) { drives.openRoot(account.id) }
    val view = drives.view(account.id)
    Row(modifier = Modifier.fillMaxWidth().padding(4.dp, 2.dp), verticalAlignment = Alignment.CenterVertically) {
        Column(modifier = Modifier.weight(1f)) {
            Text(if (account.email.isEmpty()) account.name else account.email, style = MaterialTheme.typography.labelLarge, maxLines = 1,
                 overflow = TextOverflow.Ellipsis)
            val quota = quotaText(view)
            if (quota.isNotEmpty()) Text(quota, style = MaterialTheme.typography.bodySmall, color = cs.onSurfaceVariant, maxLines = 1)
            if (view.total > 0) LinearProgressIndicator(progress = { quotaFraction(view) }, modifier = Modifier.fillMaxWidth().padding(top = 4.dp))
        }
        Spacer(modifier = Modifier.width(8.dp))
        FilledTonalButton(onClick = { drives.pickAndUpload(account.id) }) {
            Icon(AppIcons.Upload, contentDescription = null, modifier = Modifier.size(18.dp))
            Spacer(modifier = Modifier.width(6.dp))
            Text(tr("Yükle"))
        }
    }
}

// A connected device in the panel: its actions, and a place to drop files on. `shrink` (0..1) makes it
// smaller as the panel's list scrolls; `compact` is its half-width form, its actions icon buttons.
@Kompozable
fun TrayDevice(app: App, peer: Peer, copied: List<String>, text: ClipboardManager, chosen: Boolean, shrink: Float, compact: Boolean,
               onChoose: () -> Unit) {
    val cs = MaterialTheme.colorScheme
    var dragging by remember { mutableStateOf(false) }
    val drop = Modifier.dragAndDropTarget(
        shouldStartDragAndDrop = { e -> carriesFiles(e) },
        target = DragAndDropTarget(
            onDrop = { e ->
                dragging = false
                app.sendDropped(peer.id, droppedFiles(e), droppedUris(e))
                true
            },
            onEntered = { dragging = true },
            onExited = { dragging = false },
            onEnded = { dragging = false },
        ),
    )
    val battery = app.phoneBattery(peer.id)
    val sending = app.transfers().filter { it.peerId == peer.id && !it.incoming && it.active() }
    // With more than one device, a click on a card makes it the one Ctrl+V sends to (outlined).
    Card(modifier = drop.fillMaxWidth().clickable(onClick = onChoose)
                        .then(if (chosen) Modifier.border(2.dp, cs.primary, RoundedCornerShape(12.dp)) else Modifier),
         colors = CardDefaults.cardColors(containerColor = if (dragging) cs.secondaryContainer else cs.surface)) {
        if (compact) {
            Column(modifier = Modifier.fillMaxWidth().padding(10.dp, 6.dp)) {
                Row(verticalAlignment = Alignment.CenterVertically) {
                    Box {
                        Icon(AppIcons.forPlatform(peer.platform), contentDescription = null, modifier = Modifier.size(20.dp))
                        Box(modifier = Modifier.align(Alignment.TopEnd)) { OnlineDot(true) }
                    }
                    Spacer(modifier = Modifier.width(8.dp))
                    Text(peer.name, style = MaterialTheme.typography.labelLarge, maxLines = 1, overflow = TextOverflow.Ellipsis,
                         modifier = Modifier.weight(1f))
                    // The battery short: its icon says whether it charges, then the level.
                    if (battery.level >= 0) {
                        Spacer(modifier = Modifier.width(4.dp))
                        val tint = if (battery.charging) Color(0xFF2E7D32) else if (battery.level <= 15) cs.error else cs.onSurfaceVariant
                        Icon(if (battery.charging) AppIcons.BatteryCharging else AppIcons.Battery, contentDescription = batteryText(battery),
                             tint = tint, modifier = Modifier.size(14.dp))
                        Text("%${battery.level}", style = MaterialTheme.typography.labelSmall, color = tint)
                    }
                }
                Row(modifier = Modifier.fillMaxWidth().padding(top = 2.dp), horizontalArrangement = Arrangement.spacedBy(2.dp),
                    verticalAlignment = Alignment.CenterVertically) {
                    TrayDeviceAction(AppIcons.UploadFile, tr("Dosya"), false, { app.pickAndSend(peer.id) })
                    TrayDeviceAction(AppIcons.ContentPaste, tr("Pano"), false, { app.sendClipboard(peer.id, text.getText()) })
                    if (copied.isNotEmpty()) {
                        TrayDeviceAction(AppIcons.Upload, if (copied.size == 1) tr("Kopyalanan dosya") else trf("Kopyalanan {} dosya", copied.size), false,
                                         { app.sendFiles(peer.id, copied) })
                    }
                    if (peer.platform == "android") {
                        TrayDeviceAction(AppIcons.PhonelinkRing, if (battery.ringing) tr("Çalmayı durdur") else tr("Telefonu bul"), battery.ringing,
                                         { app.findPhone(peer.id, !battery.ringing) })
                        TrayDeviceAction(AppIcons.Smartphone, tr("Ekranı göster"), false, { app.startScreen(peer.id) })
                    }
                }
                for (t in sending) {
                    if (t.waiting || t.total <= 0) LinearProgressIndicator(modifier = Modifier.fillMaxWidth().padding(top = 4.dp))
                    else LinearProgressIndicator(progress = { t.fraction() }, modifier = Modifier.fillMaxWidth().padding(top = 4.dp))
                }
            }
        } else {
        Column(modifier = Modifier.fillMaxWidth().padding(12.dp, (8f - 4f * shrink).dp)) {
            Row(verticalAlignment = Alignment.CenterVertically) {
                Box {
                    Icon(AppIcons.forPlatform(peer.platform), contentDescription = null, modifier = Modifier.size((28f - 6f * shrink).dp))
                    Box(modifier = Modifier.align(Alignment.TopEnd)) { OnlineDot(true) }
                }
                Spacer(modifier = Modifier.width(12.dp))
                Column(modifier = Modifier.weight(1f)) {
                    Text(peer.name, style = MaterialTheme.typography.titleSmall)
                    if (battery.level >= 0 && !dragging) BatteryLine(battery)
                    // The hint goes away little by little as the card shrinks.
                    Box(modifier = Modifier.height((18f * (1f - shrink)).dp).clipToBounds().alpha((1f - 2f * shrink).coerceAtLeast(0f))) {
                        Text(if (dragging) tr("Göndermek için bırakın") else if (chosen) tr("Ctrl+V buraya gönderir") else tr("Dosyaları buraya sürükleyin"),
                             style = MaterialTheme.typography.bodySmall, color = cs.onSurfaceVariant, maxLines = 1)
                    }
                }
                if (peer.platform == "android") {
                    Tip(if (battery.ringing) tr("Çalmayı durdur") else tr("Telefonu bul")) { IconButton(onClick = { app.findPhone(peer.id, !battery.ringing) }) {
                        Icon(AppIcons.PhonelinkRing, contentDescription = if (battery.ringing) tr("Çalmayı durdur") else tr("Telefonu bul"),
                             tint = if (battery.ringing) cs.primary else cs.onSurfaceVariant)
                    } }
                    Tip(tr("Ekranı göster")) { IconButton(onClick = { app.startScreen(peer.id) }) { Icon(AppIcons.Smartphone, contentDescription = tr("Ekranı göster")) } }
                }
            }
            FlowRow(horizontalArrangement = Arrangement.spacedBy(6.dp), modifier = Modifier.padding(start = 40.dp)) {
                AssistChip(onClick = { app.pickAndSend(peer.id) }, label = { Text(tr("Dosya")) },
                           leadingIcon = { Icon(AppIcons.UploadFile, contentDescription = null, modifier = Modifier.size(16.dp)) })
                AssistChip(onClick = { app.sendClipboard(peer.id, text.getText()) }, label = { Text(tr("Pano")) },
                           leadingIcon = { Icon(AppIcons.ContentPaste, contentDescription = null, modifier = Modifier.size(16.dp)) })
                if (copied.isNotEmpty()) {
                    AssistChip(onClick = { app.sendFiles(peer.id, copied) },
                               label = { Text(if (copied.size == 1) tr("Kopyalanan dosya") else trf("Kopyalanan {} dosya", copied.size)) },
                               leadingIcon = { Icon(AppIcons.Upload, contentDescription = null, modifier = Modifier.size(16.dp)) })
                }
            }
            // Files on their way to it: progress and × (cancel).
            for (t in sending) {
                Row(modifier = Modifier.fillMaxWidth().padding(start = 40.dp, top = 6.dp), verticalAlignment = Alignment.CenterVertically) {
                    Column(modifier = Modifier.weight(1f)) {
                        Text(trayTransferLine(t), style = MaterialTheme.typography.bodySmall, color = cs.onSurfaceVariant, maxLines = 1,
                             overflow = TextOverflow.Ellipsis)
                        if (t.waiting || t.total <= 0) LinearProgressIndicator(modifier = Modifier.fillMaxWidth().padding(top = 4.dp))
                        else LinearProgressIndicator(progress = { t.fraction() }, modifier = Modifier.fillMaxWidth().padding(top = 4.dp))
                    }
                    Tip(tr("İptal")) { IconButton(onClick = { app.cancelTransfer(t.id) }, modifier = Modifier.size(32.dp)) {
                        Icon(Icons.Filled.Close, contentDescription = tr("İptal"), modifier = Modifier.size(18.dp))
                    } }
                }
            }
        }
        }
    }
}

// A device's action in its half-width card: a small icon button with its name as the tip.
@Kompozable
fun TrayDeviceAction(icon: ImageVector, label: String, on: Boolean, onClick: () -> Unit) {
    val cs = MaterialTheme.colorScheme
    Tip(label) { IconButton(onClick = onClick, modifier = Modifier.size(32.dp)) {
        Icon(icon, contentDescription = label, modifier = Modifier.size(18.dp), tint = if (on) cs.primary else cs.onSurfaceVariant)
    } }
}

// What plays on the phone: its cover, title and the transport buttons; lower in the compact panel.
@Kompozable
fun TrayMedia(app: App, media: PhoneMedia, compact: Boolean) {
    val cs = MaterialTheme.colorScheme
    val art by animateDpAsState(if (compact) 36.dp else 56.dp)
    val pad by animateDpAsState(if (compact) 6.dp else 10.dp)
    val button by animateDpAsState(if (compact) 34.dp else 48.dp)
    val icon by animateDpAsState(if (compact) 20.dp else 24.dp)
    Card(modifier = Modifier.fillMaxWidth()) {
        Row(modifier = Modifier.fillMaxWidth().padding(pad), verticalAlignment = Alignment.CenterVertically) {
            if (media.art.width > 0) {
                Image(media.art, contentDescription = null, modifier = Modifier.size(art).clip(RoundedCornerShape(8.dp)))
            } else {
                Box(modifier = Modifier.size(art).background(cs.primaryContainer, RoundedCornerShape(8.dp)), contentAlignment = Alignment.Center) {
                    Icon(AppIcons.VolumeUp, contentDescription = null, tint = cs.onPrimaryContainer, modifier = Modifier.size(icon))
                }
            }
            Spacer(modifier = Modifier.width(12.dp))
            Column(modifier = Modifier.weight(1f)) {
                // Both lines scroll in place when they don't fit.
                Text(media.title, style = if (compact) MaterialTheme.typography.labelLarge else MaterialTheme.typography.titleSmall,
                     maxLines = 1, modifier = Modifier.basicMarquee(iterations = MarqueeDefaults.Forever))
                Text(if (media.artist.isEmpty()) media.app else "${media.artist} · ${media.app}",
                     style = MaterialTheme.typography.labelSmall,
                     color = cs.onSurfaceVariant, maxLines = 1, modifier = Modifier.basicMarquee(iterations = MarqueeDefaults.Forever))
            }
            Tip(tr("Önceki")) { IconButton(onClick = { app.phoneMediaControl("previous") }, enabled = media.canPrevious, modifier = Modifier.size(button)) {
                Icon(Icons.Filled.KeyboardArrowLeft, contentDescription = tr("Önceki"), modifier = Modifier.size(icon))
            } }
            Tip(if (media.playing) tr("Duraklat") else tr("Çal")) { IconButton(onClick = { app.phoneMediaControl("toggle") }, modifier = Modifier.size(button)) {
                Icon(if (media.playing) Icons.Filled.Pause else Icons.Filled.PlayArrow, contentDescription = if (media.playing) tr("Duraklat") else tr("Çal"),
                     modifier = Modifier.size(icon))
            } }
            Tip(tr("Sonraki")) { IconButton(onClick = { app.phoneMediaControl("next") }, enabled = media.canNext, modifier = Modifier.size(button)) {
                Icon(Icons.Filled.KeyboardArrowRight, contentDescription = tr("Sonraki"), modifier = Modifier.size(icon))
            } }
        }
    }
}
