  // A page with no previous one to come in over still arrives, briefly: the first of a visit (its
  // reveal has no transition) and the pages shown again by the app around them.
  function arrive() {
    if (root.dataset.motion === "off") return;
    root.classList.remove("v-arriving");
    void root.offsetWidth;
    root.classList.add("v-arriving");
    setTimeout(() => root.classList.remove("v-arriving"), 400);
  }
  addEventListener("pagereveal", event => { if (!event.viewTransition) arrive(); });
  window.chrome?.webview?.addEventListener?.("message", ({data}) => {
    if (data?.type === "bunker-visibility" && data.visible === true) arrive();
  });
