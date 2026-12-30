"use strict";
const $ = (id) => document.getElementById(id);
const click = (title, fn, chosen = false) => {
  const b = document.createElement("button");
  b.type = "button";
  b.setAttribute("aria-pressed", String(chosen));
  b.textContent = title;
  b.onclick = fn;
  return b;
};
function lesson(n) {
  const l = chapters[n];
  [...$("topics").children].forEach((b, i) => b.setAttribute("aria-pressed", String(i === n)));
  $("lesson").innerHTML =
    "<h3>" +
    l.q +
    "</h3><p>" +
    l.desc +
    '</p><ol class="steps">' +
    l.steps.map((s) => "<li>" + s + "</li>").join("") +
    '</ol><p class="tip">' +
    l.tip +
    "</p>";
  function show(k) {
    $("shot").src = "示例与图解/界面/" + l.img[k][0] + ".png";
    $("shot").alt = l.topic + " · " + l.img[k][1];
    [...$("images").children].forEach((b, i) => b.setAttribute("aria-pressed", String(i === k)));
  }
  $("images").replaceChildren(...l.img.map((i, k) => click(i[1], () => show(k), k === 0)));
  show(0);
}
chapters.forEach((l, n) => {
  const b = click("", () => lesson(n));
  const num = document.createElement("span");
  num.textContent = String(n + 1).padStart(2, "0");
  b.append(num, l.short);
  $("topics").append(b);
});
lesson(0);
document
  .querySelectorAll("[data-topic]")
  .forEach((b) => (b.onclick = () => lesson(Number(b.dataset.topic))));
const viewer = $("viewer"),
  big = $("big");
document.querySelectorAll("button[data-zoom]").forEach(
  (b) =>
    (b.onclick = () => {
      const im = b.querySelector("img");
      big.className = "";
      big.src = im.src;
      big.alt = im.alt;
      $("viewerTitle").textContent = im.alt + " · 点击图片切换原尺寸";
      viewer.showModal();
      viewer.scrollTo(0, 0);
    }),
);
big.onclick = () => {
  big.classList.toggle("full");
  viewer.scrollTo(0, 0);
};
$("closeViewer").onclick = () => viewer.close();
viewer.addEventListener("click", (e) => {
  if (e.target === viewer) viewer.close();
});
const norm = (s) => s.toLowerCase().replace(/\s+/g, "");
const all = groups.flatMap((g) =>
  g.ids.map((id) => {
    const e = entries.find((i) => i.id === id);
    return { ...e, group: g, query: norm([e.name, e.desc, e.words, aliases[id] || ""].join(" ")) };
  }),
);
for (const g of groups) {
  const opt = new Option(g.name + "  ·  " + g.ids.length, g.id);
  $("category").add(opt);
}
let limit = 9;
function filter(reset = true) {
  if (reset) limit = 9;
  const g = $("category").value,
    terms = $("query").value.toLowerCase().trim().split(/\s+/).filter(Boolean);
  let rows = all.filter(
    (t) => (!g || g === t.group.id) && terms.every((w) => t.query.includes(w) || t.group.name.includes(w)),
  );
  if (terms.length) rows.sort((a, b) => score(b) - score(a));
  function score(t) {
    return terms.reduce(
      (s, w) =>
        s +
        (t.name.toLowerCase() === w
          ? 20
          : t.name.toLowerCase().includes(w)
            ? 10
            : t.query.includes(w)
              ? 3
              : 0),
      0,
    );
  }
  if (!terms.length && !g) {
    const start = [
      "@import",
      "@info",
      "farther",
      "count",
      "route",
      "clip",
      "@mapPalette",
      "@layout",
      "@relief",
    ];
    rows = [
      ...start.map((id) => all.find((t) => t.id === id)),
      ...all.filter((t) => !start.includes(t.id)),
    ];
  }
  if (g || terms.length) limit = Math.max(15, limit);
  const shown = rows.slice(0, limit);
  $("count").textContent = rows.length
    ? "找到 " + rows.length + " 项，正在显示 " + shown.length + " 项。"
    : "没有找到。试试缩短到一个词，如「高程」「裁剪」或「投影」。";
  $("results").replaceChildren(
    ...shown.map((t) => {
      const a = document.createElement("article");
      a.className = "entry";
      const g = document.createElement("span"),
        h = document.createElement("h3"),
        p = document.createElement("p");
      g.textContent = t.group.name;
      g.style.color = t.group.color;
      h.textContent = t.name;
      p.textContent = t.desc;
      a.append(g, h, p);
      if (t.note) {
        const note = document.createElement("details"),
          summary = document.createElement("summary"),
          explain = document.createElement("p");
        summary.textContent = "使用提示";
        explain.textContent = t.note;
        note.append(summary, explain);
        a.append(note);
      }
      return a;
    }),
  );
  $("more").hidden = rows.length <= limit;
  $("more").textContent = "再看 " + Math.min(12, Math.max(0, rows.length - limit)) + " 项 ↓";
}
$("more").onclick = () => {
  limit += 12;
  filter(false);
};
$("clear").onclick = () => {
  $("query").value = "";
  $("category").value = "";
  filter();
  $("query").focus();
};
$("query").addEventListener("input", () => filter());
$("category").addEventListener("change", () => filter());
document.querySelectorAll(".examples button").forEach(
  (b) =>
    (b.onclick = () => {
      $("query").value = b.textContent;
      $("category").value = "";
      filter();
    }),
);
filter();
