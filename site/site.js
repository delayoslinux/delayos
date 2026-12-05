/* DelayOS site: screenshot viewer, reveal on scroll, copy buttons, language choice. */
(function () {
  "use strict";

  /* a chosen language is remembered: the hint below is not shown again */
  function setLang(l) { try { localStorage.setItem("delayos-lang", l); } catch (e) {} }
  document.querySelectorAll("[data-setlang]").forEach(function (a) {
    a.addEventListener("click", function () { setLang(a.getAttribute("data-setlang")); });
  });

  /* English page in a Korean browser, no choice saved yet: offer the Korean page (never redirect) */
  var hint = document.body.getAttribute("data-langhint");
  if (hint === "ko") {
    var saved = null; try { saved = localStorage.getItem("delayos-lang"); } catch (e) {}
    if (!saved && (navigator.language || "").toLowerCase().indexOf("ko") === 0) {
      var bar = document.createElement("div"); bar.className = "langhint"; bar.lang = "ko";
      var a = document.createElement("a"); a.href = "/ko/" + location.hash; a.textContent = "한국어로 보기 →";
      a.addEventListener("click", function () { setLang("ko"); });
      var x = document.createElement("button"); x.type = "button"; x.setAttribute("aria-label", "Close"); x.textContent = "×";
      x.addEventListener("click", function () { setLang("en"); bar.remove(); });
      bar.appendChild(a); bar.appendChild(x);
      document.body.insertBefore(bar, document.body.firstChild);
    }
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
      es.forEach(function (e) { if (e.isIntersecting) { e.target.classList.add("in"); io.unobserve(e.target); } });
    }, { rootMargin: "0px 0px -8% 0px", threshold: 0.08 });
    rv.forEach(function (el) { io.observe(el); });
  } else {
    rv.forEach(function (el) { el.classList.add("in"); });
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
  var shots = [].slice.call(document.querySelectorAll(".gallery img, .hero-shot img")), cur = 0, last = null;
  function caption(img) { var f = img.closest("figure").querySelector("figcaption"); return f ? f.textContent : img.alt; }
  function show(i) { cur = (i + shots.length) % shots.length; big.src = shots[cur].src; big.alt = shots[cur].alt; cap.textContent = caption(shots[cur]); }
  function open(i) { last = document.activeElement; show(i); box.hidden = false; document.body.style.overflow = "hidden"; box.querySelector(".lb-close").focus(); }
  function close() { box.hidden = true; document.body.style.overflow = ""; if (last) last.focus(); }
  shots.forEach(function (img, i) {
    img.tabIndex = 0; img.setAttribute("role", "button");
    img.addEventListener("click", function () { open(i); });
    img.addEventListener("keydown", function (e) { if (e.key === "Enter" || e.key === " ") { e.preventDefault(); open(i); } });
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
