// AirLink's UI. The phone as a computer's touchpad, presenter or gamepad; on the computer, the
// question whether a phone may.
// The @Kompozable functions are Kotlin, turned into C++ by kompozc (one module with ui.cpp and
// the other ui_*.cpp files); the helpers they share are in ui_common.hpp.

#include "ui_common.hpp"

// The computer: a phone (not trusted) asks to drive it.
@Kompozable
fun RemoteRequestDialog(app: App) {
    val r = app.remoteRequest()
    if (r != null) {
        val request = r!!
        AlertDialog(
            onDismissRequest = {},
            icon = { Icon(AppIcons.Gamepad, contentDescription = null) },
            title = { Text(trf("{} bu bilgisayarı kumanda olarak kullanmak istiyor", request.peerName)) },
            text = { Text(tr("İzin verirseniz telefon bu bilgisayarın faresini, klavyesini ve bir oyun kumandasını kullanabilir; bu oturum boyunca geçerli.")) },
            confirmButton = { TextButton(onClick = { app.answerRemote(true) }) { Text(tr("İzin ver")) } },
            dismissButton = { TextButton(onClick = { app.answerRemote(false) }) { Text(tr("Reddet")) } },
        )
    }
}

// The phone: the computer driven, by mode. While the computer is asked, and if it says no, that.
@Kompozable
fun RemoteScreen(app: App) {
    val cs = MaterialTheme.colorScheme
    val status = app.remoteStatus()
    var mode by remember { mutableStateOf(0) }  // 0 touchpad, 1 presenter, 2 gamepad
    var motion by remember { mutableStateOf(true) }
    LaunchedEffect(mode, status, motion) {
        if (status == "live") {
            if (mode == 2) app.setGamepadMode(true, motion)
            else {
                app.setGamepadMode(false, false)
                app.remoteSend("gamepad.close", "{}")
            }
        }
    }
    DisposableEffect(Unit) {
        onDispose { app.setGamepadMode(false, false) }
    }
    if (status != "live") {
        Column(modifier = Modifier.fillMaxSize().windowInsetsPadding(WindowInsets.safeDrawing).padding(24.dp), horizontalAlignment = Alignment.CenterHorizontally,
               verticalArrangement = Arrangement.Center) {
            if (status == "asking") {
                CircularProgressIndicator()
                Spacer(modifier = Modifier.height(16.dp))
                Text(trf("{} cihazında onaylayın…", app.peerName(app.remotePeer())), textAlign = TextAlign.Center)
            } else {
                Text(if (status == "denied") tr("Bilgisayar izin vermedi") else tr("Bağlantı bitti"), textAlign = TextAlign.Center)
            }
            Spacer(modifier = Modifier.height(16.dp))
            TextButton(onClick = { app.stopRemote() }) { Text(tr("Kapat")) }
        }
        return
    }
    if (mode == 2) {
        GamepadSurface(app, motion, onMotion = { motion = it }, onExit = { mode = 0 })
        return
    }
    Column(modifier = Modifier.fillMaxSize().windowInsetsPadding(WindowInsets.safeDrawing)) {
        Row(modifier = Modifier.fillMaxWidth().padding(start = 16.dp, end = 8.dp, top = 8.dp), verticalAlignment = Alignment.CenterVertically) {
            Text(app.peerName(app.remotePeer()), style = MaterialTheme.typography.titleMedium, modifier = Modifier.weight(1f),
                 maxLines = 1, overflow = TextOverflow.Ellipsis)
            Button(onClick = { app.stopRemote() }) { Text(tr("Bitir")) }
        }
        PrimaryTabRow(selectedTabIndex = mode) {
            Tab(selected = mode == 0, onClick = { mode = 0 }, text = { Text(tr("Dokunmatik yüzey")) })
            Tab(selected = mode == 1, onClick = { mode = 1 }, text = { Text(tr("Sunum")) })
            Tab(selected = mode == 2, onClick = { mode = 2 }, text = { Text(tr("Oyun")) })
        }
        if (mode == 0) TouchpadPanel(app) else PresenterPanel(app)
    }
}

// The phone's screen as a touchpad, its buttons under it and keys a tap away.
@Kompozable
fun TouchpadPanel(app: App) {
    val cs = MaterialTheme.colorScheme
    val density = LocalDensity.current.density
    val pad = remember { newTouchpad(app) }
    Column(modifier = Modifier.fillMaxSize().padding(12.dp), verticalArrangement = Arrangement.spacedBy(8.dp)) {
        Box(modifier = Modifier.weight(1f).fillMaxWidth().background(cs.surfaceContainerHigh, RoundedCornerShape(20.dp))
                           .pointerInput(Unit) {
                               while (true) {
                                   val e = awaitPointerEvent()
                                   touchpadFeed(pad, e, density)
                               }
                           },
            contentAlignment = Alignment.Center) {
            Text(tr("Bir parmak: imleç · dokun: tıkla · iki parmak: kaydır, dokun: sağ tık · dokun ve tut: sürükle"),
                 style = MaterialTheme.typography.bodySmall, color = cs.onSurfaceVariant, textAlign = TextAlign.Center,
                 modifier = Modifier.padding(24.dp))
        }
        Row(modifier = Modifier.fillMaxWidth().height(64.dp), horizontalArrangement = Arrangement.spacedBy(8.dp)) {
            HoldButton(tr("Sol"), modifier = Modifier.weight(1f).fillMaxHeight(),
                       onDown = { app.remoteSend("remote.button", "{\"button\":\"left\",\"down\":true}") },
                       onUp = { app.remoteSend("remote.button", "{\"button\":\"left\",\"down\":false}") })
            HoldButton(tr("Sağ"), modifier = Modifier.weight(1f).fillMaxHeight(),
                       onDown = { app.remoteSend("remote.button", "{\"button\":\"right\",\"down\":true}") },
                       onUp = { app.remoteSend("remote.button", "{\"button\":\"right\",\"down\":false}") })
        }
        FlowRow(horizontalArrangement = Arrangement.spacedBy(6.dp)) {
            for (k in remoteKeys()) {
                AssistChip(onClick = { app.remoteSend("remote.key", remoteKeyBody(k)) }, label = { Text(remoteKeyLabel(k)) })
            }
        }
    }
}

// A button held as long as the finger is on it.
@Kompozable
fun HoldButton(label: String, modifier: Modifier, onDown: () -> Unit, onUp: () -> Unit) {
    val cs = MaterialTheme.colorScheme
    var held by remember { mutableStateOf(false) }
    Box(modifier = modifier.background(if (held) cs.primary else cs.secondaryContainer, RoundedCornerShape(16.dp))
                       .pointerInput(Unit) {
                           while (true) {
                               val e = awaitPointerEvent()
                               if (e.type == PointerEventType.Press && !held) {
                                   held = true
                                   onDown()
                               } else if ((e.type == PointerEventType.Release || e.type == PointerEventType.Cancel) && held) {
                                   held = false
                                   onUp()
                               }
                           }
                       },
        contentAlignment = Alignment.Center) {
        Text(label, color = if (held) cs.onPrimary else cs.onSecondaryContainer, style = MaterialTheme.typography.titleMedium)
    }
}

// The presenter: next and previous large, start, end and blank the screen, and the time.
@Kompozable
fun PresenterPanel(app: App) {
    val cs = MaterialTheme.colorScheme
    var startedAt by remember { mutableStateOf(0L) }
    var now by remember { mutableStateOf(nowMs()) }
    LaunchedEffect(startedAt) {
        while (startedAt > 0L) {
            now = nowMs()
            delay(1000)
        }
    }
    Column(modifier = Modifier.fillMaxSize().padding(12.dp), verticalArrangement = Arrangement.spacedBy(10.dp)) {
        Row(modifier = Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.spacedBy(8.dp)) {
            FilledTonalButton(onClick = {
                app.remoteSend("remote.key", "{\"key\":\"F5\"}")
                startedAt = nowMs()
            }, modifier = Modifier.weight(1f)) { Text(tr("Başlat")) }
            FilledTonalButton(onClick = { app.remoteSend("remote.key", "{\"key\":\"b\"}") }, modifier = Modifier.weight(1f)) { Text(tr("Karart")) }
            FilledTonalButton(onClick = {
                app.remoteSend("remote.key", "{\"key\":\"Escape\"}")
                startedAt = 0L
            }, modifier = Modifier.weight(1f)) { Text(tr("Bitir")) }
        }
        Text(if (startedAt > 0L) elapsed(startedAt, now) else " ", style = MaterialTheme.typography.displaySmall, color = cs.primary,
             modifier = Modifier.align(Alignment.CenterHorizontally))
        Box(modifier = Modifier.weight(1f).fillMaxWidth().background(cs.primaryContainer, RoundedCornerShape(24.dp))
                           .clickable(onClick = { app.remoteSend("remote.key", "{\"key\":\"Right\"}") }),
            contentAlignment = Alignment.Center) {
            Row(verticalAlignment = Alignment.CenterVertically) {
                Text(tr("Sonraki"), style = MaterialTheme.typography.headlineMedium, color = cs.onPrimaryContainer)
                Icon(Icons.Filled.KeyboardArrowRight, contentDescription = null, tint = cs.onPrimaryContainer, modifier = Modifier.size(48.dp))
            }
        }
        Box(modifier = Modifier.height(96.dp).fillMaxWidth().background(cs.secondaryContainer, RoundedCornerShape(24.dp))
                           .clickable(onClick = { app.remoteSend("remote.key", "{\"key\":\"Left\"}") }),
            contentAlignment = Alignment.Center) {
            Row(verticalAlignment = Alignment.CenterVertically) {
                Icon(Icons.Filled.KeyboardArrowLeft, contentDescription = null, tint = cs.onSecondaryContainer, modifier = Modifier.size(36.dp))
                Text(tr("Önceki"), style = MaterialTheme.typography.titleLarge, color = cs.onSecondaryContainer)
            }
        }
    }
}

// The gamepad: the DualSense's controls across the phone held sideways; the fingers routed to them
// (GamepadInput), the touchpad's fingers sent as the controller's.
@Kompozable
fun GamepadSurface(app: App, motion: Boolean, onMotion: (Boolean) -> Unit, onExit: () -> Unit) {
    val cs = MaterialTheme.colorScheme
    val density = LocalDensity.current.density
    val pad = remember { newGamepad(app) }
    var size by remember { mutableStateOf(Size(0f, 0f)) }
    LaunchedEffect(Unit) {
        while (true) {
            delay(50)
            gamepadTick(pad)
        }
    }
    val controls = gamepadControls(pad, size.width, size.height)  // (Kompoz's sizes and touches are in dp)
    val light = app.gamepadLight()
    val breath by rememberInfiniteTransition().animateFloat(
        initialValue = 0.15f, targetValue = 0.85f,
        animationSpec = infiniteRepeatable(tween(1600), RepeatMode.Reverse))
    val lightColor = if (light >= 0L) lightBarColor(light) else Color.White.copy(alpha = breath)
    val theme = app.gameTheme()
    Box(modifier = Modifier.fillMaxSize().background(Color(0xFF14161C)).onSizeChanged { size = it }
                       .pointerInput(Unit) {
                           while (true) {
                               val e = awaitPointerEvent()
                               gamepadFeed(pad, e, 1f)
                           }
                       }) {
        // The game's painting under the controls.
        if (app.gamepadArtOn()) Canvas(modifier = Modifier.fillMaxSize().clipToBounds()) {
            for (a in gamepadArt(theme, size.width, size.height)) drawPath(a.path, a.color, alpha = a.alpha, style = a.style)
        }
        for (c in controls) {
            val tone = if (c.pressed) cs.primary else Color(0xE61A1C22)
            val shape = if (c.round) CircleShape else RoundedCornerShape(14.dp)
            if (c.kind == PadKind.Stick) {
                Box(modifier = Modifier.offset(c.x.dp, c.y.dp).size(c.w.dp, c.h.dp).background(Color(0xD91A1C22), CircleShape)
                                   .border(2.dp, if (c.pressed) cs.primary else Color.White.copy(alpha = 0.2f), CircleShape))
                val knob = c.w * 0.42f
                Box(modifier = Modifier.offset((c.x + c.w / 2 - knob / 2 + c.knobX * (c.w / 2 - knob / 2)).dp,
                                               (c.y + c.h / 2 - knob / 2 + c.knobY * (c.h / 2 - knob / 2)).dp)
                                   .size(knob.dp).background(Color.White.copy(alpha = 0.35f), CircleShape))
            } else if (c.kind == PadKind.Dpad) {
                // Four keys apart, as the DualSense's, each lit as its direction is held.
                val key = c.w * 0.34f
                val mid = c.w / 2 - key / 2
                for (d in 0 until 4) {
                    val kx = if (d == 0 || d == 2) c.x + mid else if (d == 1) c.x + c.w - key else c.x
                    val ky = if (d == 1 || d == 3) c.y + mid else if (d == 0) c.y else c.y + c.h - key
                    val lit = dpadHeld(pad, d)
                    Box(modifier = Modifier.offset(kx.dp, ky.dp).size(key.dp).background(if (lit) cs.primary else Color(0xE61A1C22), RoundedCornerShape(10.dp))
                                       .border(1.dp, Color.White.copy(alpha = 0.25f), RoundedCornerShape(10.dp)),
                        contentAlignment = Alignment.Center) {
                        Text(dpadArrow(d), color = Color.White, style = MaterialTheme.typography.titleMedium)
                    }
                }
            } else if (c.kind == PadKind.Touchpad) {
                // The light bar round it, as a DualSense's: the game's colour, else white breathing
                // while connected.
                Box(modifier = Modifier.offset((c.x - 5f).dp, (c.y - 5f).dp).size((c.w + 10f).dp, (c.h + 10f).dp)
                                   .border(3.dp, lightColor, RoundedCornerShape(22.dp)))
                Box(modifier = Modifier.offset(c.x.dp, c.y.dp).size(c.w.dp, c.h.dp).background(Color(0xCC1A1C22), RoundedCornerShape(18.dp))
                                   .border(1.dp, Color.White.copy(alpha = 0.18f), RoundedCornerShape(18.dp)))
            } else {
                Box(modifier = Modifier.offset(c.x.dp, c.y.dp).size(c.w.dp, c.h.dp).background(tone, shape).border(1.dp, Color.White.copy(alpha = 0.25f), shape),
                    contentAlignment = Alignment.Center) {
                    if (isFaceButton(c.id)) Icon(faceIcon(c.id), contentDescription = c.label, tint = Color.White, modifier = Modifier.size((c.w * 0.75f).dp))
                    else Text(c.label, color = Color.White, style = if (c.round && c.w > 40f) MaterialTheme.typography.titleLarge else MaterialTheme.typography.labelMedium)
                }
            }
        }
        // Leaving it, and the motion sensor on or off (top middle, over the touchpad).
        Row(modifier = Modifier.align(Alignment.BottomCenter).padding(bottom = 6.dp), horizontalArrangement = Arrangement.spacedBy(4.dp)) {
            Tip(tr("Oyun kumandasından çık")) { IconButton(onClick = onExit) { Icon(Icons.Filled.Close, contentDescription = tr("Oyun kumandasından çık"), tint = Color.White.copy(alpha = 0.6f)) } }
            Tip(if (motion) tr("Hareket sensörünü kapat") else tr("Hareket sensörünü aç")) { IconButton(onClick = { onMotion(!motion) }) {
                Icon(AppIcons.ScreenRotation, contentDescription = if (motion) tr("Hareket sensörünü kapat") else tr("Hareket sensörünü aç"),
                     tint = if (motion) cs.primary else Color.White.copy(alpha = 0.4f))
            } }
            // The microphone, as the DualSense's: on or off; a ring that grows as it hears, the
            // button orange while a game shows it muted.
            val micOn = app.gamepadMic()
            val level = app.micLevel()
            val muted = app.micMuteLight()
            Box(modifier = Modifier.size(48.dp), contentAlignment = Alignment.Center) {
                // (in a box of its own size: the ring grows inside it, the buttons beside stay put)
                if (micOn) Box(modifier = Modifier.size((28f + level * 18f).dp).background(cs.primary.copy(alpha = 0.18f + level * 0.3f), CircleShape))
                Tip(if (micOn) tr("Mikrofonu kapat") else tr("Mikrofonu aç")) { IconButton(onClick = { app.setGamepadMic(!micOn) }) {
                    Icon(if (micOn) AppIcons.Mic else AppIcons.MicOff, contentDescription = if (micOn) tr("Mikrofonu kapat") else tr("Mikrofonu aç"),
                         tint = if (muted) Color(0xFFFF9F43) else if (micOn) cs.primary else Color.White.copy(alpha = 0.4f))
                } }
            }
        }
        val error = app.remoteGamepadError()
        if (error.isNotEmpty()) {
            Text(gamepadProblem(error), color = cs.error, style = MaterialTheme.typography.bodySmall, textAlign = TextAlign.Center,
                 modifier = Modifier.align(Alignment.Center).background(Color.Black.copy(alpha = 0.7f), RoundedCornerShape(8.dp)).padding(12.dp))
        }
    }
}

// Preview (KOMPOZ_PREVIEW=GamepadArtPreview): paintings for a few made-up games.
@Preview(widthDp = 880, heightDp = 1260)
@Kompozable
fun GamepadArtPreview() {
    MaterialTheme {
        Column(modifier = Modifier.fillMaxSize().background(Color.Black)) {
            for (seed in previewSeeds()) {
                Canvas(modifier = Modifier.fillMaxWidth().height(206.dp).padding(bottom = 4.dp).clipToBounds()) {
                    for (a in gamepadArt(previewTheme(seed), size.width, size.height)) drawPath(a.path, a.color, alpha = a.alpha, style = a.style)
                }
            }
        }
    }
}
