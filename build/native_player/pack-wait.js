  // Switching, moving or removing a pack takes the server a few seconds, and the page shows nothing
  // until its answer. The row says at once that it is at work; the server reports no amount, so the
  // bar only runs.
  document.addEventListener("submit",event=>{
    const row=event.target.closest?.(".tx-pack");
    if(!row)return;
    setTimeout(()=>{
      if(event.defaultPrevented||row.classList.contains("tx-working"))return;
      const bar=make("i","tx-wait");
      bar.setAttribute("role","progressbar");bar.setAttribute("aria-label",event.submitter?.title||"");
      row.classList.add("tx-working");row.setAttribute("aria-busy","true");row.append(bar);
      for(const b of $$(".tx-pack button"))b.disabled=true;
    });
  });
  // Back to this page from the browser's memory: nothing is at work any more.
  addEventListener("pageshow",event=>{
    if(!event.persisted)return;
    for(const row of $$(".tx-working")){row.classList.remove("tx-working");row.removeAttribute("aria-busy");$(".tx-wait",row)?.remove()}
    for(const b of $$(".tx-pack button"))b.disabled=false;
  });
