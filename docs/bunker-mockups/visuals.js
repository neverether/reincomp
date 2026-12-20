'use strict'

// Inline SVG charts, local game sprites and the original line marks used in this study.
const visual = (()=>{
  const embedded = null
  const ink=['var(--sage)','var(--gold)','var(--ocean)','var(--terra)','var(--plum)','var(--rule)']
  const clamp=(n,max=1)=>Math.max(0,Math.min(max,n))
  const label=t=>String(t).replaceAll('&','&amp;').replaceAll('"','&quot;').replaceAll('<','&lt;').replaceAll('>','&gt;')
  function image(name,kind='',cls='',alt=''){
    const code=catalog.figures[name]||name
    const small=/\b(tiny|token|mini-event|badge)\b/.test(cls)
    const variant=small&&catalog.native[code+'.icon']?'icon':kind
    const key=variant&&catalog.native[code+'.'+variant]?code+'.'+variant:code
    const path=catalog.native[key]
    // Archive images stay in the media table to avoid embedding a second copy.
    const src=path?(embedded?embedded[key]:path.startsWith('@/')?'.local/'+path.slice(2):'../../../bunker/inputs/'+path)
      :(/^(?:[es]-\d+|g\d+)$/.test(key)?archiveDesk.assetURL(key):'')
    const sprite=src?`<img draggable="false" alt="${label(alt)}" src="${src}" decoding="sync">`:''
    return `<span class="art ${cls}" data-art="${label(key)}" data-fallback="${label(String(name).substring(0,1))}" ${alt?'':'aria-hidden="true"'}>${sprite}</span>`
  }
  // The small fallback is also useful in an isolated source checkout without Bunker inputs.
  document.addEventListener('error',event=>{
    const img=event.target
    if(img instanceof HTMLImageElement && img.parentNode?.classList.contains('art'))img.remove()
  },true)
  const stars=n=>`<span class="stars" aria-label="${n} stars">${'★'.repeat(n)}</span>`
  function arc(value,max,opts={}){
    const frac=clamp(value/(max||1)), size=opts.size||4
    const ticks=opts.ticks?'<circle cx="50" cy="50" r="47" pathLength="60" stroke="currentColor" stroke-dasharray=".17 .83" stroke-width="3" opacity=".55"/>':''
    return `<div class="dial-data ${opts.cls||''}" role="img" aria-label="${label(opts.alt||value+' of '+max)}">
      <svg viewBox="0 0 100 100" fill="none" aria-hidden="true">${ticks}
        <circle cx="50" cy="50" r="40" stroke="var(--hair)" stroke-width="${size}"/>
        <circle cx="50" cy="50" r="40" pathLength="100" stroke="${opts.color||ink[0]}" stroke-width="${size}" stroke-dasharray="${100*frac} 100" transform="rotate(-90 50 50)"/>
      </svg>${opts.center||''}</div>`
  }
  function ring(series,main,sub){
    const total=series.reduce((a,n)=>a+Math.max(0,n),0)||1
    let start=0
    const paths=series.map((value,i)=>{
      const n=Math.max(0,value)*100/total
      const path=`<circle cx="70" cy="70" r="53" pathLength="100" stroke="${ink[i%ink.length]}" stroke-width="15" stroke-dasharray="${Math.max(0,n-Math.min(.7,n*.14))} 100" stroke-dashoffset="${-start}" transform="rotate(-90 70 70)"/>`
      start+=n
      return path
    }).join('')
    return `<div class="ring-plot"><svg viewBox="0 0 140 140" fill="none" aria-hidden="true">
      <circle cx="70" cy="70" r="66" stroke="var(--rule)" stroke-dasharray="1 3"/>
      <circle cx="70" cy="70" r="41" stroke="var(--hair)" stroke-width=".6"/>${paths}</svg>
      <div><b>${main}</b><small>${sub}</small></div></div>`
  }
  function rail(value,max=100,color=0,cls=''){
    return `<svg viewBox="0 0 200 7" class="rail-plot ${cls}" preserveAspectRatio="none" aria-hidden="true">
      <path d="M0 3.5H200" stroke="var(--hair)" stroke-width="6"/>
      <path d="M0 3.5H${200*clamp(value/(max||1))}" stroke="${ink[color%ink.length]}" stroke-width="6"/></svg>`
  }
  function segments(value,max,count=16,color=0){
    const pct=clamp(value/(max||1))
    return `<svg viewBox="0 0 ${10*count} 10" preserveAspectRatio="none" class="segments" aria-hidden="true">${Array.from({length:count},(_,i)=>{
      const width=clamp(count*pct-i)*8
      return `<rect x="${10*i}" width="8" height="10" fill="var(--hair)"/><rect x="${10*i}" width="${width}" height="10" fill="${ink[color]}"/>`
    }).join('')}</svg>`
  }
  const dot=i=>`<svg class="legend-key" viewBox="0 0 12 12" aria-hidden="true"><path d="M6 0 12 6 6 12 0 6Z" fill="${ink[i%ink.length]}"/></svg>`
  const emblem=(kind='')=>`<svg viewBox="0 0 120 120" fill="none" aria-hidden="true" class="compass ${kind}">
    <circle cx="60" cy="60" r="49" stroke="currentColor" stroke-width=".6"/>
    <circle cx="60" cy="60" r="53" stroke="currentColor" stroke-width="2.8" pathLength="120" stroke-dasharray=".22 .78"/>
    <path d="M4 60 60 4l56 56-56 56ZM60 0v120M0 60h120" stroke-width=".55" stroke="currentColor"/>
    <path d="M60 0 64 6l-4 6-4-6ZM60 108l4 6-4 6-4-6ZM0 60l6-4 6 4-6 4ZM108 60l6-4 6 4-6 4Z" fill="currentColor"/></svg>`
  const stat=(name,value,max,color=0)=>`<div class="stat-line"><span>${name}</span>${rail(value,max,color)}<b>${Number(value).toLocaleString('en-US')}</b></div>`
  function radar(names,values,labelText){
    const xy=(i,f=1)=>{
      const a=(Math.PI*2*i)/names.length-Math.PI/2
      return [100+f*64*Math.cos(a),83+f*64*Math.sin(a)]
    }
    const pts=f=>names.map((n,i)=>xy(i,f).join(',')).join(' ')
    return `<svg class="radar" viewBox="0 0 200 168" role="img" aria-label="${label(labelText)}">
      ${[.25,.5,.75,1].map(f=>`<polygon points="${pts(f)}" fill="none" stroke="var(--hair)"/>`).join('')}
      ${names.map((n,i)=>`<line x1="100" y1="83" x2="${xy(i)[0]}" y2="${xy(i)[1]}" stroke="var(--hair)"/>`).join('')}
      <polygon points="${values.map((v,i)=>xy(i,clamp(v)).join(',')).join(' ')}" stroke="var(--sage)" stroke-width="1.6" fill="var(--sage)" fill-opacity=".24"/>
      ${names.map((n,i)=>`<circle cx="${xy(i,clamp(values[i]))[0]}" cy="${xy(i,clamp(values[i]))[1]}" r="2.5" fill="var(--sage)"/>
        <text x="${xy(i,1.21)[0]}" y="${xy(i,1.21)[1]+3}" text-anchor="middle" fill="currentColor">${label(n)}</text>`).join('')}</svg>`
  }
  return {image,stars,arc,ring,rail,segments,dot,stat,emblem,radar,ink,label}
})()
