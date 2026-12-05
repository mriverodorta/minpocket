// SPDX-License-Identifier: GPL-2.0-only
// Requires @resvg/resvg-js. Assets are pinned under native/icons/sources.
const fs=require('fs'),path=require('path'),{Resvg}=require('@resvg/resvg-js');
const root=path.resolve(__dirname,'..'),out=path.join(root,'native/icons');
const semantics=['search','home','book_open','star','bookmark','compass','volume_2','wifi','gamepad','folder','globe','clock','grid_3x3','sliders','album','deno','tools','sliders_vertical','monitor','power','file',
'mp1_button_a_outline','mp1_button_b_outline','mp1_button_x_outline','mp1_button_y_outline','mp1_button_left_outline','mp1_button_right_outline','mp1_button_function_outline','mp1_button_l1_outline','mp1_button_r1_outline','mp1_button_l2_outline','mp1_button_r2_outline','mp1_button_select_outline','mp1_button_start_outline',
'battery_0','battery_1','battery_2','battery_3','wifi_offline','wifi_0','wifi_1','wifi_2','wifi_3','task','download','alert'];
const svg=(body)=>`<svg xmlns="http://www.w3.org/2000/svg" width="48" height="48" viewBox="0 0 48 48">${body}</svg>`;
function authored(name,family){
 const stroke=family==='phosphor'?2.3:family==='material'?3:2.6;
 if(name.startsWith('battery_')){const count=+name.slice(-1);let parts=`<rect x="5" y="12" width="35" height="24" rx="4" fill="none" stroke="white" stroke-width="${stroke}"/><rect x="42" y="20" width="3" height="8" rx="1" fill="white"/>`;for(let i=0;i<count;i++)parts+=`<rect x="${11+i*9}" y="18" width="5" height="12" rx="1" fill="white"/>`;return svg(parts)}
 if(name==='wifi_offline')return svg(`<path d="M9 8L39 40" fill="none" stroke="white" stroke-width="${stroke}" stroke-linecap="round"/>`);
 if(/^wifi_[0-3]$/.test(name)){const level=+name.slice(-1);let parts='<circle cx="24" cy="36" r="2.2" fill="white"/>';const arcs=['M17 29Q24 22 31 29','M11 23Q24 10 37 23','M5 17Q24 -2 43 17'];for(let i=0;i<level;i++)parts+=`<path d="${arcs[i]}" stroke="white" stroke-width="${stroke}" stroke-linecap="round" fill="none"/>`;return svg(parts)}
 if(name==='task')return svg(`<rect x="12" y="5" width="25" height="38" rx="4" fill="none" stroke="white" stroke-width="${stroke}"/><path d="M18 16H31M18 24H31M18 32H27" stroke="white" stroke-width="${stroke}" stroke-linecap="round"/>`);
 if(name==='download')return svg(`<path d="M24 5V30M15 22L24 31L33 22M8 33V42H40V33" fill="none" stroke="white" stroke-width="${stroke}" stroke-linecap="round" stroke-linejoin="round"/>`);
 if(name==='alert')return svg(`<path d="M24 6L44 41H4Z" fill="none" stroke="white" stroke-width="${stroke}" stroke-linejoin="round"/><path d="M24 18V29" stroke="white" stroke-width="${stroke}" stroke-linecap="round"/><circle cx="24" cy="35" r="1.6" fill="white"/>`);
 if(name.startsWith('mp1_button_')){
  const labels={a:'A',b:'B',x:'X',y:'Y',function:'Fn',l1:'L1',r1:'R1',l2:'L2',r2:'R2',select:'SEL',start:'STA'};const key=name.slice(11,-8);let body=/^[abxy]$/.test(key)?`<circle cx="24" cy="24" r="19" fill="none" stroke="white" stroke-width="2.6"/>`:`<rect x="4" y="6" width="40" height="36" rx="8" fill="none" stroke="white" stroke-width="2.6"/>`;
  if(key==='left'||key==='right'){let arrow=key==='left'?'M28 15L18 24L28 33':'M20 15L30 24L20 33';body+=`<path d="${arrow}" fill="none" stroke="white" stroke-width="3" stroke-linecap="round" stroke-linejoin="round"/>`}
  else{const text=labels[key];if(!text)throw Error('Missing control '+key);body+=`<text x="24" y="${text.length===3?29:31}" text-anchor="middle" font-family="Inter" font-size="${text.length===3?13:text.length===2?18:23}" fill="white">${text}</text>`}return svg(body)
 }
 return null;
}
const identities=[];
for(const file of ['pixelarticons-font.generated.h','button-prompts-extended.h','apps/file-manager/icons.h']){
 const text=fs.readFileSync(path.join(root,'native',file),'utf8');const pattern=/static const uint8_t mp_icon_font_(\w+)\[[^;]+?=\s*\{([\s\S]*?)\n\};/g;
 for(const match of text.matchAll(pattern)){const index=semantics.indexOf(match[1]);if(index<0)continue;const data=Buffer.from(match[2].match(/\d+/g).map(Number));if(data.length!==1024)throw Error(file+' '+match[1]);let hash=14695981039346656037n;for(const byte of data)hash=BigInt.asUintN(64,(hash^BigInt(byte))*1099511628211n);identities.push({hash,index,name:match[1]});}
}
fs.writeFileSync(path.join(out,'identities.generated.h'),'// SPDX-License-Identifier: GPL-2.0-only\n// Generated semantic identities for immutable legacy 32px masks.\nstatic const struct {uint64_t hash;unsigned id;} mp_icon_identities[]={\n'+identities.map(x=>`{UINT64_C(0x${x.hash.toString(16)}),${x.index}}, /* ${x.name} */`).join('\n')+'\n};\n');
for(const family of ['lucide','material','phosphor','tabler']){
 const masks=[];
 for(const edge of [32,48])for(const name of semantics){let source=authored(name,family);if(!source){const file=path.join(out,'sources',family,name+'.svg');source=fs.readFileSync(file,'utf8').replaceAll('currentColor','white')};const resvg=new Resvg(source,{fitTo:{mode:'width',value:edge},font:{loadSystemFonts:false,fontFiles:[path.join(root,'native/fonts/smooth/inter.ttf')],defaultFontFamily:'Inter'}});const result=resvg.render(),pixels=result.pixels,mask=Buffer.alloc(edge*edge);for(let i=0;i<mask.length;i++)mask[i]=pixels[i*4+3];if(!mask.some(x=>x))throw Error('Empty '+family+' '+name);masks.push(mask)}
 const header=Buffer.alloc(16);header.write('MPICON1\0',0,'ascii');header.writeUInt32LE(semantics.length,8);header.writeUInt32LE(1,12);fs.writeFileSync(path.join(out,'smooth',family+'.mpi'),Buffer.concat([header,...masks]));
}
fs.writeFileSync(path.join(out,'semantics.json'),JSON.stringify(semantics,null,2)+'\n');
console.log('Generated four stateful icon packs, '+semantics.length+' semantic glyphs, and '+identities.length+' legacy identities.');
