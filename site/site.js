/* DelayOS site: screenshot viewer, reveal on scroll, copy buttons, language choice, the small motions. */
(function () {
  "use strict";
  var still = window.matchMedia && matchMedia("(prefers-reduced-motion: reduce)").matches;

  /* a chosen language is remembered: the hint below is not shown again */
  function setLang(l) { try { localStorage.setItem("delayos-lang", l); } catch (e) {} }
  document.querySelectorAll("[data-setlang]").forEach(function (a) {
    a.addEventListener("click", function () { setLang(a.getAttribute("data-setlang")); });
  });

  /* English page, no choice saved yet: offer the reader's own language if the site has it (never redirect) */
  var OFFER = {
    "ko": ["/ko/", "한국어로 보기"], "ja": ["/ja/", "日本語で見る"], "zh-cn": ["/zh-cn/", "查看简体中文版"], "zh-tw": ["/zh-tw/", "查看繁體中文版"],
    "de": ["/de/", "Auf Deutsch ansehen"], "fr": ["/fr/", "Voir en français"], "es": ["/es/", "Ver en español"], "pt-br": ["/pt-br/", "Ver em português"],
    "it": ["/it/", "Vedi in italiano"], "nl": ["/nl/", "Bekijk in het Nederlands"], "pl": ["/pl/", "Zobacz po polsku"], "ru": ["/ru/", "Открыть на русском"],
    "uk": ["/uk/", "Відкрити українською"], "tr": ["/tr/", "Türkçe görüntüle"], "ar": ["/ar/", "عرض بالعربية"], "hi": ["/hi/", "हिन्दी में देखें"],
    "th": ["/th/", "ดูเป็นภาษาไทย"], "vi": ["/vi/", "Xem bằng tiếng Việt"], "id": ["/id/", "Lihat dalam Bahasa Indonesia"]
  };
  function offerFor(tags) {
    for (var i = 0; i < tags.length; i++) {
      var t = (tags[i] || "").toLowerCase();
      if (t.indexOf("en") === 0) return null;                  /* English comes first for this reader */
      if (t === "zh-hk" || t === "zh-mo" || t.indexOf("zh-hant") === 0) t = "zh-tw";
      else if (t.indexOf("zh") === 0) t = "zh-cn";
      else if (t.indexOf("pt") === 0) t = "pt-br";
      else t = t.split("-")[0];
      if (OFFER[t]) return [t, OFFER[t]];
    }
    return null;
  }
  if (document.body.getAttribute("data-langhint") === "auto") {
    var saved = null; try { saved = localStorage.getItem("delayos-lang"); } catch (e) {}
    var o = saved ? null : offerFor(navigator.languages && navigator.languages.length ? navigator.languages : [navigator.language]);
    if (o) {
      var sub = /\/install\/?$/.test(location.pathname) ? "install/" : "";
      var bar = document.createElement("div"); bar.className = "langhint"; bar.lang = o[0];
      if (o[0] === "ar") bar.dir = "rtl";
      var a = document.createElement("a"); a.href = o[1][0] + sub + location.hash; a.textContent = o[1][1] + " →";
      a.addEventListener("click", function () { setLang(o[0]); });
      var x = document.createElement("button"); x.type = "button"; x.setAttribute("aria-label", "Close"); x.textContent = "×";
      x.addEventListener("click", function () { setLang("en"); bar.remove(); });
      bar.appendChild(a); bar.appendChild(x);
      document.body.insertBefore(bar, document.body.firstChild);
    }
  }

  /* the language menu closes on a click elsewhere or Esc */
  var langs = document.querySelector("details.langs");
  if (langs) {
    document.addEventListener("click", function (e) { if (langs.open && !langs.contains(e.target)) langs.open = false; });
    document.addEventListener("keydown", function (e) { if (e.key === "Escape" && langs.open) { langs.open = false; langs.querySelector("summary").focus(); } });
  }

  /* a guide picture that is not there yet: leave the figure out rather than show a broken image */
  document.querySelectorAll(".shot img").forEach(function (img) {
    function gone() { img.closest("figure").style.display = "none"; }
    if (img.complete && img.naturalWidth === 0 && img.currentSrc) gone();
    else img.addEventListener("error", gone);
  });

  /* reveal on scroll */
  var rv = [].slice.call(document.querySelectorAll(".rv"));
  if ("IntersectionObserver" in window) {
    var io = new IntersectionObserver(function (es) {
      es.forEach(function (e) {
        if (!e.isIntersecting) return;
        /* cards that come in together appear one after another */
        var t = e.target, sib = [].slice.call(t.parentNode.children).filter(function (c) { return c.classList.contains("rv"); });
        var d = Math.min(sib.indexOf(t), 5) * 70;
        if (d && !still) {
          t.style.transitionDelay = d + "ms";
          setTimeout(function () { t.style.transitionDelay = ""; }, d + 700);
        }
        t.classList.add("in"); io.unobserve(t);
      });
    }, { rootMargin: "0px 0px -8% 0px", threshold: 0.08 });
    rv.forEach(function (el) { io.observe(el); });
  } else {
    rv.forEach(function (el) { el.classList.add("in"); });
  }

  /* the light on a card follows the mouse */
  if (!still && matchMedia("(hover: hover)").matches) {
    document.querySelectorAll(".card").forEach(function (c) {
      c.addEventListener("pointermove", function (e) {
        var r = c.getBoundingClientRect();
        c.style.setProperty("--mx", (e.clientX - r.left) + "px");
        c.style.setProperty("--my", (e.clientY - r.top) + "px");
      });
    });
  }

  /* the big desktop picture leans back a little and straightens while you scroll */
  var hs = document.querySelector(".hero-shot");
  if (hs && !still) {
    var ticking = false;
    function tilt() {
      ticking = false;
      var p = Math.min(Math.max(window.scrollY / 420, 0), 1);
      hs.style.setProperty("--tilt", (10 * (1 - p)).toFixed(2) + "deg");
      hs.style.setProperty("--sc", (0.95 + 0.05 * p).toFixed(3));
    }
    tilt();
    window.addEventListener("scroll", function () { if (!ticking) { ticking = true; requestAnimationFrame(tilt); } }, { passive: true });
  }

  /* screenshots: a big picture and thumbnails; it moves on by itself until someone picks one */
  var stage = document.querySelector(".stage img"), stageCap = document.querySelector(".stage figcaption");
  var ths = [].slice.call(document.querySelectorAll(".th")), at = 0, auto = !still, timer = null, seen = false, DUR = 6000;
  function pick(i, user) {
    at = (i + ths.length) % ths.length;
    var b = ths[at];
    ths.forEach(function (t, k) { t.classList.toggle("on", k === at); t.setAttribute("aria-pressed", k === at ? "true" : "false"); t.querySelector(".bar").classList.remove("run"); });
    if (user) { auto = false; clearTimeout(timer); }
    var src = b.getAttribute("data-full");
    if (stage.getAttribute("src") !== src) {
      var pre = new Image(); pre.src = src;
      stage.classList.add("swap");
      function put() { stage.src = src; stage.alt = b.getAttribute("data-alt"); stageCap.textContent = b.getAttribute("data-cap"); stage.classList.remove("swap"); }
      if (pre.decode) pre.decode().then(put, put); else setTimeout(put, 200);
    }
    if (auto && seen) run();
  }
  function run() {
    clearTimeout(timer);
    var bar = ths[at].querySelector(".bar");
    void bar.offsetWidth; bar.style.setProperty("--dur", DUR + "ms"); bar.classList.add("run");
    timer = setTimeout(function () { pick(at + 1, false); }, DUR);
  }
  if (stage && ths.length) {
    ths.forEach(function (t, i) { t.addEventListener("click", function () { pick(i, true); }); });
    var showEl = document.querySelector(".show");
    showEl.addEventListener("pointerenter", function () { if (auto) { clearTimeout(timer); ths[at].querySelector(".bar").classList.remove("run"); } });
    showEl.addEventListener("pointerleave", function () { if (auto && seen) run(); });
    if ("IntersectionObserver" in window && auto) {
      new IntersectionObserver(function (es) {
        es.forEach(function (e) {
          seen = e.isIntersecting;
          if (!auto) return;
          if (seen) run(); else { clearTimeout(timer); ths[at].querySelector(".bar").classList.remove("run"); }
        });
      }, { threshold: 0.4 }).observe(showEl);
    }
  }

  /* copy a SHA-256 */
  document.querySelectorAll(".copy").forEach(function (b) {
    var label = b.textContent;
    b.addEventListener("click", function () {
      var text = b.parentNode.querySelector("code").textContent.trim();
      function done(ok) { b.textContent = ok ? (b.getAttribute("data-done") || "Copied") : label; setTimeout(function () { b.textContent = label; }, 1600); }
      if (navigator.clipboard) navigator.clipboard.writeText(text).then(function () { done(true); }, function () { done(false); });
      else { var r = document.createRange(); r.selectNodeContents(b.parentNode.querySelector("code")); var s = getSelection(); s.removeAllRanges(); s.addRange(r); }
    });
  });

  /* screenshots open large: Esc / click outside closes, arrow keys move */
  var box = document.getElementById("lightbox");
  if (!box) return;
  var big = box.querySelector("img"), cap = box.querySelector("figcaption");
  /* the desktop picture first, then every screenshot of the gallery */
  var shots = [], cur = 0, last = null, heroImg = document.querySelector(".hero-shot img");
  if (heroImg) shots.push({ src: heroImg.getAttribute("src"), alt: heroImg.alt, cap: heroImg.alt });
  ths.forEach(function (t) { shots.push({ src: t.getAttribute("data-full"), alt: t.getAttribute("data-alt"), cap: t.getAttribute("data-cap") }); });
  function show(i) { cur = (i + shots.length) % shots.length; big.src = shots[cur].src; big.alt = shots[cur].alt; cap.textContent = shots[cur].cap; }
  function open(i) { last = document.activeElement; show(i); box.hidden = false; document.body.style.overflow = "hidden"; box.querySelector(".lb-close").focus(); }
  function close() { box.hidden = true; document.body.style.overflow = ""; if (last) last.focus(); }
  var off = heroImg ? 1 : 0;
  [heroImg, stage].forEach(function (img) {
    if (!img) return;
    img.tabIndex = 0; img.setAttribute("role", "button");
    function go() { if (img === stage) { auto = false; clearTimeout(timer); open(at + off); } else open(0); }
    img.addEventListener("click", go);
    img.addEventListener("keydown", function (e) { if (e.key === "Enter" || e.key === " ") { e.preventDefault(); go(); } });
  });
  box.addEventListener("click", function (e) { if (e.target === box || e.target.tagName === "FIGURE") close(); });
  box.querySelector(".lb-close").addEventListener("click", close);
  box.querySelector(".lb-prev").addEventListener("click", function () { show(cur - 1); });
  box.querySelector(".lb-next").addEventListener("click", function () { show(cur + 1); });
  document.addEventListener("keydown", function (e) {
    if (box.hidden) return;
    if (e.key === "Escape") close();
    else if (e.key === "ArrowLeft") show(cur - 1);
    else if (e.key === "ArrowRight") show(cur + 1);
  });
})();
