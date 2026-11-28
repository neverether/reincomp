  const grantRows = new Map(Array.from(document.querySelectorAll("form[data-grant]"), row => [row.dataset.id, row]));
  const formatCount = new Intl.NumberFormat({{ text_language()|tojson }}, {numberingSystem: "latn"});
  const ownedLabel = {{ t("pods.player.owned_count", owned="{owned}", total="{total}")|tojson }};
  const missingLabel = {{ t("pods.player.grant_missing", n="{n}")|tojson }};

  function refreshGrantCounts() {
    let totalOwned = 0;
    for (const list of document.querySelectorAll(".grant-list[data-group]")) {
      const total = list.querySelectorAll("form[data-grant]").length;
      const owned = list.querySelectorAll("form[data-grant].owned").length;
      list.previousElementSibling.querySelector(".group-stats").textContent = owned + "/" + total;
      totalOwned += owned;
    }
    document.querySelector("[data-catalog-count]").textContent = fmt(ownedLabel, {
      owned: formatCount.format(totalOwned), total: formatCount.format(grantRows.size)
    });
    const missing = grantRows.size - totalOwned;
    const button = document.getElementById("grant-missing-btn");
    if (button.dataset.busy !== "1") {
      button.disabled = missing === 0;
      button.textContent = fmt(missingLabel, {n: formatCount.format(missing)});
    }
  }

  function applyResults(results) {
    let added = 0;
    for (const result of results) {
      const form = grantRows.get(String(result.{{ result_key }}));
      if (!form || form.classList.contains("owned")) continue;
      const badge = form.querySelector("[data-current] .status-pill");
      badge.classList.replace("offline", "online");
      badge.textContent = MSG.owned;
      const checkbox = form.querySelector("[data-amount]");
      checkbox.checked = false;
      checkbox.disabled = true;
      form.querySelector("button[type=submit]").disabled = true;
      form.classList.add("grant-success", "owned");
      added++;
    }
    refreshGrantCounts();
    return added;
  }
