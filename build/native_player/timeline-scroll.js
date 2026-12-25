    // Sideways through time: a sideways wheel (or Shift and the wheel) and a drag with the mouse. Where the
    // chart is wider than its frame, as on a phone, the frame scrolls first and time moves on at its ends.
    let slid=0,queued=0,held=null,dragged=false;
    function slide(px){
      const room=board.scrollWidth-board.clientWidth;
      if(room>1&&(px<0?board.scrollLeft>0:board.scrollLeft<room-1)){board.scrollLeft+=px;return}
      slid+=px*(hi-lo)/board.scrollWidth;
      if(queued)return;
      queued=requestAnimationFrame(()=>{
        queued=0;
        const days=Math.trunc(slid/DAY),next=clamp(lo+days*DAY,start,finish-span());
        slid=next===lo&&days?0:slid-days*DAY;
        if(next===lo)return;
        const top=board.scrollTop;
        anchor=next+span()/2;draw(false);board.scrollTop=top;
      });
    }
    board.addEventListener("wheel",ev=>{
      if(ev.ctrlKey||ev.metaKey||state.list)return;
      const x=ev.shiftKey&&!ev.deltaX?ev.deltaY:ev.deltaX;
      if(!x||(!ev.shiftKey&&Math.abs(x)<Math.abs(ev.deltaY)))return;
      ev.preventDefault();
      slide(ev.deltaMode===1?x*40:ev.deltaMode===2?x*board.clientWidth:x);
    },{passive:false});
    board.addEventListener("pointerdown",ev=>{
      held=ev.pointerType==="mouse"&&!ev.button&&!state.list?{id:ev.pointerId,x:ev.clientX,moved:false}:null;
    });
    board.addEventListener("pointermove",ev=>{
      if(!held||ev.pointerId!==held.id)return;
      const dx=ev.clientX-held.x;
      if(!held.moved&&Math.abs(dx)<6)return;
      if(!held.moved){held.moved=true;board.setPointerCapture(held.id);board.classList.add("rt-dragging")}
      held.x=ev.clientX;slide(-dx);
    });
    const letGo=()=>{
      // The click that ends a drag is not a choice of what lies under it.
      if(held?.moved){dragged=true;setTimeout(()=>{dragged=false})}
      held=null;board.classList.remove("rt-dragging");
    };
    board.addEventListener("pointerup",letGo);
    board.addEventListener("pointercancel",letGo);
    board.addEventListener("click",ev=>{if(dragged){ev.stopPropagation();ev.preventDefault()}},true);
