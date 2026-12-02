// The pictures full screen: a click (or Enter) on a screenshot or an animation opens it over the
// page. The wheel, a double click or double tap, two fingers, or + and - zoom it; dragging moves a
// zoomed picture; the arrows (and a swipe, unzoomed) go to the next picture of the same section;
// Escape, the x or a click beside the picture closes it.
(function () {
  var tr = document.documentElement.lang === 'tr';
  var T = tr
    ? { close: 'Kapat', zin: 'Yakınlaştır', zout: 'Uzaklaştır', prev: 'Önceki', next: 'Sonraki', label: 'Görsel' }
    : { close: 'Close', zin: 'Zoom in', zout: 'Zoom out', prev: 'Previous', next: 'Next', label: 'Picture' };
  var MAX = 6;

  var pics = Array.prototype.slice.call(document.querySelectorAll('main .hero-shot, main .fling img, main .anims img, main .shots img'));
  if (!pics.length) return;

  // The box: the picture, and its buttons.
  var box = document.createElement('div');
  box.className = 'viewer';
  box.hidden = true;
  box.setAttribute('role', 'dialog');
  box.setAttribute('aria-modal', 'true');
  box.setAttribute('aria-label', T.label);
  box.innerHTML =
    '<img class="viewer-img" alt="">' +
    '<div class="viewer-bar">' +
    '<button type="button" class="viewer-zout" aria-label="' + T.zout + '" title="' + T.zout + '">−</button>' +
    '<button type="button" class="viewer-zin" aria-label="' + T.zin + '" title="' + T.zin + '">+</button>' +
    '<button type="button" class="viewer-close" aria-label="' + T.close + '" title="' + T.close + '">×</button>' +
    '</div>' +
    '<button type="button" class="viewer-prev" aria-label="' + T.prev + '" title="' + T.prev + '">‹</button>' +
    '<button type="button" class="viewer-next" aria-label="' + T.next + '" title="' + T.next + '">›</button>' +
    '<span class="viewer-count" aria-live="polite"></span>';
  document.body.appendChild(box);
  var img = box.querySelector('.viewer-img');
  var prevB = box.querySelector('.viewer-prev'), nextB = box.querySelector('.viewer-next');
  var count = box.querySelector('.viewer-count');

  var group = [], index = 0, opener = null;
  var s = 1, x = 0, y = 0;  // zoom, and the picture's offset from the middle (px)

  function fitted() {
    // The picture's size at zoom 1 (as the stylesheet fits it in the screen).
    return { w: img.offsetWidth || 1, h: img.offsetHeight || 1 };
  }
  function clamp() {
    var f = fitted(), W = box.clientWidth, H = box.clientHeight;
    var mx = Math.max(0, (f.w * s - W) / 2), my = Math.max(0, (f.h * s - H) / 2);
    x = Math.min(mx, Math.max(-mx, x));
    y = Math.min(my, Math.max(-my, y));
  }
  function apply(animate) {
    clamp();
    img.style.transition = animate ? 'transform .18s ease-out' : 'none';
    img.style.transform = 'translate(' + x + 'px,' + y + 'px) scale(' + s + ')';
    box.classList.toggle('zoomed', s > 1.001);
  }
  // Zoom to `to`, keeping the point (px, py) of the screen where it is.
  function zoomAt(to, px, py, animate) {
    to = Math.min(MAX, Math.max(1, to));
    var cx = box.clientWidth / 2, cy = box.clientHeight / 2;
    var k = to / s;
    x = px - cx - (px - cx - x) * k;
    y = py - cy - (py - cy - y) * k;
    s = to;
    if (s === 1) { x = 0; y = 0; }
    apply(animate);
  }
  function zoomMiddle(factor) {
    zoomAt(s * factor, box.clientWidth / 2, box.clientHeight / 2, true);
  }

  function show(i) {
    index = (i + group.length) % group.length;
    var p = group[index];
    img.src = p.currentSrc || p.src;
    img.alt = p.alt || '';
    s = 1; x = 0; y = 0;
    apply(false);
    var many = group.length > 1;
    prevB.hidden = nextB.hidden = !many;
    count.textContent = many ? (index + 1) + ' / ' + group.length : '';
  }
  function open(p) {
    // Its group: the pictures of the same section (the feature's panel, or the one picture).
    var sec = p.closest('[role=tabpanel], section') || document.body;
    group = pics.filter(function (q) { return sec.contains(q); });
    opener = p;
    box.hidden = false;
    document.documentElement.classList.add('viewer-open');
    show(group.indexOf(p));
    box.querySelector('.viewer-close').focus();
  }
  function close() {
    box.hidden = true;
    img.removeAttribute('src');
    document.documentElement.classList.remove('viewer-open');
    if (opener) opener.focus();
  }

  pics.forEach(function (p) {
    p.classList.add('zoomable');
    p.tabIndex = 0;
    p.setAttribute('role', 'button');
    p.addEventListener('click', function () { open(p); });
    p.addEventListener('keydown', function (e) {
      if (e.key === 'Enter' || e.key === ' ') { e.preventDefault(); open(p); }
    });
  });

  box.querySelector('.viewer-close').addEventListener('click', close);
  box.querySelector('.viewer-zin').addEventListener('click', function () { zoomMiddle(1.6); });
  box.querySelector('.viewer-zout').addEventListener('click', function () { zoomMiddle(1 / 1.6); });
  prevB.addEventListener('click', function () { show(index - 1); });
  nextB.addEventListener('click', function () { show(index + 1); });

  box.addEventListener('keydown', function (e) {
    if (e.key === 'Escape') { e.preventDefault(); close(); }
    else if (e.key === 'ArrowRight' && group.length > 1 && s === 1) show(index + 1);
    else if (e.key === 'ArrowLeft' && group.length > 1 && s === 1) show(index - 1);
    else if (e.key === '+' || e.key === '=') zoomMiddle(1.6);
    else if (e.key === '-') zoomMiddle(1 / 1.6);
    else if (e.key === 'Tab') {
      // (the focus stays in the box)
      var f = Array.prototype.filter.call(box.querySelectorAll('button'), function (b) { return !b.hidden; });
      var i = f.indexOf(document.activeElement);
      e.preventDefault();
      f[(i + (e.shiftKey ? f.length - 1 : 1)) % f.length].focus();
    }
  });

  box.addEventListener('wheel', function (e) {
    e.preventDefault();
    zoomAt(s * Math.exp(-e.deltaY * (e.deltaMode === 1 ? 0.05 : 0.0018)), e.clientX, e.clientY, false);
  }, { passive: false });

  // (on the box: with the pointer captured, the clicks' target is the box)
  function onPicture(e) { return document.elementFromPoint(e.clientX, e.clientY) === img; }
  var lastType = 'mouse';
  box.addEventListener('dblclick', function (e) {
    // (touch's double tap is handled with the pointers below)
    if (lastType !== 'mouse' || e.target.closest('button') || !onPicture(e)) return;
    e.preventDefault();
    zoomAt(s > 1.001 ? 1 : 2.5, e.clientX, e.clientY, true);
  });

  // Pointers: a drag moves a zoomed picture, two fingers zoom, a swipe goes to the next one,
  // a tap beside the picture closes. (Touch's double tap: two taps close together.)
  var pts = {}, start = null, moved = false, lastTap = 0;
  function list() { return Object.keys(pts).map(function (k) { return pts[k]; }); }
  function snapshot() {
    var l = list();
    if (l.length >= 2) {
      var a = l[0], b = l[1];
      start = { pinch: true, d: Math.hypot(a.x - b.x, a.y - b.y) || 1, mx: (a.x + b.x) / 2, my: (a.y + b.y) / 2, s: s, x: x, y: y };
    } else if (l.length === 1) {
      start = { pinch: false, px: l[0].x, py: l[0].y, x: x, y: y };
    } else start = null;
  }
  box.addEventListener('pointerdown', function (e) {
    if (e.target.closest('button')) return;
    lastType = e.pointerType;
    box.setPointerCapture(e.pointerId);
    pts[e.pointerId] = { x: e.clientX, y: e.clientY };
    moved = false;
    snapshot();
  });
  box.addEventListener('pointermove', function (e) {
    if (!pts[e.pointerId] || !start) return;
    pts[e.pointerId] = { x: e.clientX, y: e.clientY };
    var l = list();
    if (start.pinch && l.length >= 2) {
      var a = l[0], b = l[1];
      var d = Math.hypot(a.x - b.x, a.y - b.y), mx = (a.x + b.x) / 2, my = (a.y + b.y) / 2;
      s = start.s; x = start.x + (mx - start.mx); y = start.y + (my - start.my);
      zoomAt(start.s * d / start.d, mx, my, false);
      moved = true;
    } else if (!start.pinch) {
      var dx = e.clientX - start.px, dy = e.clientY - start.py;
      if (Math.abs(dx) + Math.abs(dy) > 6) moved = true;
      if (s > 1.001) { x = start.x + dx; y = start.y + dy; apply(false); }
    }
  });
  function up(e) {
    if (!pts[e.pointerId]) return;
    var wasPinch = start && start.pinch;
    var single = start && !start.pinch ? start : null;
    delete pts[e.pointerId];
    if (list().length) { snapshot(); return; }
    start = null;
    if (wasPinch || !single) return;
    var dx = e.clientX - single.px, dy = e.clientY - single.py;
    if (moved) {
      // A swipe on an unzoomed picture: the next or the previous one.
      if (s <= 1.001 && group.length > 1 && Math.abs(dx) > 60 && Math.abs(dx) > Math.abs(dy) * 1.5) show(index + (dx < 0 ? 1 : -1));
      return;
    }
    if (e.pointerType !== 'mouse') {
      var now = Date.now();
      if (now - lastTap < 300) { lastTap = 0; zoomAt(s > 1.001 ? 1 : 2.5, e.clientX, e.clientY, true); return; }
      lastTap = now;
    }
    // A click or a tap beside the picture closes it (after a moment, so a double tap can come).
    if (!onPicture(e)) {
      if (e.pointerType === 'mouse') close();
      else setTimeout(function () { if (lastTap && Date.now() - lastTap >= 300 && !box.hidden) close(); }, 320);
    }
  }
  box.addEventListener('pointerup', up);
  box.addEventListener('pointercancel', function (e) { delete pts[e.pointerId]; snapshot(); });

  window.addEventListener('resize', function () { if (!box.hidden) apply(false); });
})();
