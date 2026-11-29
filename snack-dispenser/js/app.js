import { ready, dengar, baca, tulis, hapus, tambahNomor, cap } from './firebase.js';
// Logika alur: state, harga, timer pembayaran, proses penakaran dari ESP32.
const st={k:null,g:100,gA:100,gB:150,gs:'100',gsA:'100',gsB:'150',n:1,scr:'s1',prev:'s4',uid:null,no:null,menunggu:false,tmo:null,gen:0,alasan:''};
const PR={A:0,B:0},NM={A:'',B:''},NR={A:'',B:''},DS={A:'',B:''},KC={A:false,B:false}; // diisi dari Firebase
const esc=t=>String(t).replace(/[&<>"]/g,c=>({'&':'&amp;','<':'&lt;','>':'&gt;','"':'&quot;'}[c]));
const $=document.getElementById('stage');
let tm=null;
const rp=n=>'Rp'+n.toLocaleString('id-ID');
const trx=()=>'TRX'+String(st.no||st.n).padStart(3,'0');
const fill=(t,v)=>t.replace(/\{\{(\w+)\}\}/g,(_,k)=>v[k]??'');
const sv=(k,w,h)=>D.S[k].replace('width="240" height="190"',`width="${w}" height="${h}"`);
const disp=k=>{if(k==='A')return D.DISP;
  return D.DISP.replace(/<ellipse cx="([\d.]+)" cy="([\d.]+)" rx="([\d.]+)" ry="[\d.]+"[^>]*fill="([^"]+)"><\/ellipse>/g,(m,x,y,r,f)=>`<circle cx="${x}" cy="${y}" r="${(r*0.82).toFixed(1)}" fill="${{'#EDB94E':'#F6A94B','#F3C762':'#F9B95F','#E8AE3D':'#F29A36'}[f]||f}"></circle>`).replace(/#B9801A/g,'#C9661A')};
const tot=()=>st.k==='M'?st.gA*PR.A+st.gB*PR.B:st.g*PR[st.k];
const wt=()=>st.k==='M'?st.gA+st.gB:st.g;
const items=()=>st.k==='M'?[['A',st.gA],['B',st.gB]]:[[st.k,st.g]];
const stop=()=>{clearInterval(tm);tm=null};
const BATAS_ESP=15000; // ms menunggu jawaban ESP32
// Layar Pesanan Ditolak: dibuat dari layar Transaksi Dibatalkan (gaya sama, ikon "dilarang")
D.T.s12=D.T.s9
  .replace('aria-label="Dibatalkan"','aria-label="Ditolak"')
  .replace('<path d="M36 36l24 24M60 36L36 60" stroke="#B3382C" stroke-width="6" stroke-linecap="round"></path>','<path d="M34 48h28" stroke="#B3382C" stroke-width="6" stroke-linecap="round"></path>')
  .replace('Transaksi Dibatalkan','Pesanan Ditolak')
  .replace('Pembayaran dibatalkan oleh pelanggan.','Pesananmu tidak dapat diproses saat ini.')
  .replace('Dispenser tidak dijalankan dan tidak ada snack yang dikeluarkan. Pesanan {{trx}} tidak diproses.','{{alasan}} Dispenser tidak dijalankan dan tidak ada snack yang dikeluarkan. {{ket}}');
// Kode alasan (ditulis ESP32 di pesananAktif/alasan) -> kalimat untuk pembeli
const ALASAN={
  stok_kurang:'Stok snack tidak mencukupi untuk jumlah yang dipesan.',
  snack_terkunci:'Snack yang dipilih sedang tidak tersedia.',
  data_tidak_valid:'Data pesanan tidak valid.',
  alat_sibuk:'Dispenser sedang melayani pesanan lain. Silakan coba lagi sebentar lagi.',
  _:'Pesananmu tidak dapat diproses.'
};
// Ganti nama/harga tetap di template dengan token dari Firebase
const tpl=t=>t.split('Snack A').join('{{nmA}}').split('Snack B').join('{{nmB}}').split('Rp50/gram').join('{{rpA}}/gram').split('Rp70/gram').join('{{rpB}}/gram');
// Validasi satu kolom gram. Hasil: '' jika benar, atau teks pesan kesalahan.
function cek(t){
  if(t==='')return 'Jumlah gram wajib diisi.';
  if(!/^\d+$/.test(t))return 'Masukkan angka bulat saja, tanpa huruf, spasi, atau titik.';
  const n=parseInt(t,10);
  if(n<10)return 'Minimal 10 gram.';
  if(n%10!==0)return 'Jumlah harus kelipatan 10 gram.';
  if(n>200)return 'Maksimal 200 gram per jenis.';
  return '';
}
const eh=m=>m?`<div style="margin-top: 12px; font-size: 15px; font-weight: 600; color: #B3261E">${m}</div>`:'';
const off=(h,a)=>h.replace('data-a="'+a+'" style="border: 0; background: #F28C38; color: #493426; cursor: pointer;','disabled style="border: 0; background: #E3D5C5; color: #A8998A; cursor: not-allowed;');
const up=t=>Math.min(200,Math.floor((parseInt(t,10)||0)/10)*10+10);
const dn=t=>Math.max(10,Math.ceil((parseInt(t,10)||20)/10)*10-10);
function kartu(k){
  const lock=k==='M'?(KC.A||KC.B):KC[k];
  let x=D.C[k][st.k===k?1:0];
  if(k==='A')x=x.replace('>Snack A</div>','>'+NM.A+'</div>').replace('>Keripik kentang asin</div>','>'+DS.A+'</div>').replace('>Rp50</span>','>'+rp(PR.A)+'</span>');
  if(k==='B')x=x.replace('>Snack B</div>','>'+NM.B+'</div>').replace('>Bola jagung keju</div>','>'+DS.B+'</div>').replace('>Rp70</span>','>'+rp(PR.B)+'</span>');
  if(k==='M')x=x.replace('Atur gram Snack A dan B sendiri','Atur gram '+NM.A+' dan '+NM.B+' sendiri');
  if((st.k&&st.k!==k)||lock)x=x.replace('cursor: pointer; ','cursor: pointer; filter: grayscale(1); opacity: 0.55; ');
  if(lock)x=x.replace('data-a="pick:'+k+'"','').replace('cursor: pointer;','cursor: not-allowed;');
  return x;
}
function go(s){stop();st.scr=s;if(s==='s5')pay();if(s==='s6'||s==='s7'){st.p=0;st.ph=0;st.pa=0;st.pb=0}if(s==='s8'||s==='s9'||s==='s10'||s==='s11'||s==='s12')bersihkan();draw()}
const FINAL=['selesai','dibatalkan','ditolak','gagal'];
// Hapus pesanan aktif milik pembeli ini (bila masih boleh dibatalkan pembeli).
async function bersihkan(){
  try{
    const cur=await baca('pesananAktif');
    if(!cur||cur.uid!==st.uid)return;
    if(cur.status==='menunggu_validasi'||cur.status==='disetujui')await tulis('pesananAktif/status','dibatalkan');
    else if(!FINAL.includes(cur.status))return; // sudah dibayar / diproses: urusan ESP32
    await hapus('pesananAktif');
  }catch(e){console.error('Gagal membersihkan pesanan:',e)}
}
// Batalkan proses pembuatan pesanan yang sedang berjalan di browser.
function batalBuat(){st.gen++;st.menunggu=false;clearTimeout(st.tmo)}
// Buat pesanan di Firebase lalu tunggu ESP32 menyetujui atau menolak.
async function buat(){
  if(st.menunggu)return;
  if((st.k==='A'&&KC.A)||(st.k==='B'&&KC.B)||(st.k==='M'&&(KC.A||KC.B))){st.alasan='snack_terkunci';go('s12');return}
  st.menunggu=true;const gen=++st.gen,ok=()=>gen===st.gen;
  try{
    const cur=await baca('pesananAktif');
    if(cur){
      if(cur.uid===st.uid)await bersihkan();
      else if(cur.waktuPesan<Date.now()-900000)await hapus('pesananAktif');
      else{console.warn('Alat sedang melayani pesanan lain.');st.menunggu=false;st.alasan='alat_sibuk';go('s12');return}
    }
    if(!ok())return;
    const n=await tambahNomor();
    if(!ok())return;
    st.no=n;
    const gA=st.k==='B'?0:st.k==='M'?st.gA:st.g,gB=st.k==='A'?0:st.k==='M'?st.gB:st.g;
    await tulis('pesananAktif',{nomor:trx(),uid:st.uid,pilihan:st.k,gramA:gA,gramB:gB,namaA:NR.A,namaB:NR.B,hargaA:PR.A,hargaB:PR.B,total:gA*PR.A+gB*PR.B,status:'menunggu_validasi',waktuPesan:cap()});
    if(!ok()){bersihkan();return}
    st.tmo=setTimeout(()=>{if(st.menunggu&&ok()){console.error('ESP32 tidak merespons dalam batas waktu.');st.menunggu=false;go('s11')}},BATAS_ESP);
  }catch(e){console.error('Gagal membuat pesanan:',e);st.menunggu=false;go('s11')}
}
function draw(){
  const s=st.scr,T=tpl(D.T[s]),v={trx:trx(),total:rp(tot()),gT:wt(),nmA:NM.A,nmB:NM.B,rpA:rp(PR.A),rpB:rp(PR.B)};
  let h;
  if(s==='s1'){let t=T;if(!st.k)t=t.replace('data-a="next1" style="border: 0; cursor: pointer; background: #F28C38; color: #493426','disabled style="border: 0; cursor: not-allowed; background: #E3D5C5; color: #A8998A');h=fill(t,{cA:kartu('A'),cB:kartu('B'),cM:kartu('M')})}
  else if(s==='s2'){const k=st.k,m=cek(st.gs);
    let t=T.replace('readonly=""','inputmode="numeric" maxlength="6" autocomplete="off"').replace('value="{{g}}"','value="{{gs}}"').replace('<ul style="margin: 16px 0 0;','{{err}}<ul style="margin: 16px 0 0;');
    if(m)t=off(t,'next2');
    h=fill(t,{...v,err:eh(m),gs:esc(st.gs),name:NM[k],desc:DS[k],price:PR[k],g:st.g,svg300:sv(k,300,238)})}
  else if(s==='s3'){const mA=cek(st.gsA),mB=cek(st.gsB);
    let t=T.split('readonly=""').join('inputmode="numeric" maxlength="6" autocomplete="off"').replace('value="{{gA}}"','value="{{gsA}}"').replace('value="{{gB}}"','value="{{gsB}}"');
    let n=0;t=t.replace(/<div style="[^"]*">Maksimal 200 gram per jenis\.<\/div>/g,x=>(n++===0?'{{errA}}':'{{errB}}')+x);
    if(mA||mB)t=off(t,'next2');
    h=fill(t,{...v,errA:eh(mA),errB:eh(mB),gsA:esc(st.gsA),gsB:esc(st.gsB),gA:st.gA,gB:st.gB,subA:rp(st.gA*PR.A),subB:rp(st.gB*PR.B),pct:Math.min(100,(st.gA+st.gB)/4)})}
  else if(s==='s4'){const r=items().map(([k,g])=>fill(tpl(D.ROW[k]),{...v,g,price:PR[k],amt:rp(g*PR[k])})).join('');let t=T;if(st.menunggu)t=off(t,'pay').replace('>Lanjut Pembayaran<','>Memeriksa pesanan...<');h=fill(t,{...v,rows:r})}
  else if(s==='s5'){const r=items().map(([k,g])=>fill(k==='A'?D.LA:D.LB,{name:NM[k],g,amt:rp(g*PR[k])})).join('');
    const m=Math.floor(st.left/60),sc=st.left%60;h=fill(T,{...v,lines:r,mm:String(m).padStart(2,'0')+':'+String(sc).padStart(2,'0'),pct:st.left/1.2})}
  else if(s==='s6'){const k=st.k;
    h=fill(T,{...v,name:NM[k],svg72:sv(k,72,58),disp:disp(k),t:st.g,o:Math.floor(st.g*st.p),p:Math.floor(st.p*100)})}
  else if(s==='s7')h=fill(T,{...v,steps:steps(),cards:cards()});
  else if(s==='s12')h=fill(T,{...v,alasan:ALASAN[st.alasan]||ALASAN._,ket:st.no?'Pesanan '+trx()+' tidak diproses.':'Pesananmu tidak diproses.'});
  else if(s==='s8')h=fill(T,{...v,rows:items().map(([k,g])=>fill(D.DONE,{name:NM[k],g})).join('')});
  else h=fill(T,v);
  $.innerHTML=h;
}
function pay(){st.left=120;tm=setInterval(()=>{st.left--;if(st.left<=0)go('s10');else draw()},1000)}
const ck='<svg width="36" height="36" viewBox="0 0 36 36" role="img" aria-label="Selesai"><circle cx="18" cy="18" r="18" fill="#1F7A52"></circle><path d="M10 18.5l5.5 5.5L26 12.5" fill="none" stroke="#FFFFFF" stroke-width="3.5" stroke-linecap="round" stroke-linejoin="round"></path></svg>';
function steps(){
  const ph=st.ph,S=['wait','wait','wait','wait'];
  if(ph===0)S[0]='act';else{S[0]='done';S[1]='done'}
  if(ph===2)S[2]='act';if(ph===3){S[2]='done';S[3]='done'}
  const T=['1. Pengeluaran '+NM.A,'2. '+NM.A+' selesai','3. Pengeluaran '+NM.B,'4. '+NM.B+' selesai'];
  const sub=[['Menunggu','Sedang berjalan','Selesai'],['Menunggu','',st.gA+' gram keluar'],['Menunggu','Sedang berjalan','Selesai'],['Menunggu','',st.gB+' gram keluar']];
  return S.map((s,i)=>{
    const ic=s==='done'?ck:s==='act'?'<div style="width: 36px; height: 36px; box-sizing: border-box; border-radius: 50%; background: #F28C38; border: 3px solid #493426; display: flex; align-items: center; justify-content: center"><div style="width: 10px; height: 10px; border-radius: 50%; background: #493426"></div></div>':'<div style="width: 36px; height: 36px; box-sizing: border-box; border-radius: 50%; border: 3px solid #E3C9AE; background: #FFFFFF"></div>';
    const ln=i<3?`<div style="width: 3px; height: 40px; background: ${s==='done'?'#1F7A52':'#E3C9AE'}"></div>`:'';
    const tx=`padding-top: 4px; font-size: 17px; font-weight: ${s==='act'?700:600}${s==='wait'?'; color: #6B5444':''}`;
    const sb=`font-size: 14px; font-weight: ${s==='act'?600:400}; color: ${s==='act'?'#493426':'#6B5444'}`;
    const l=s==='done'?sub[i][2]:s==='act'?sub[i][1]:sub[i][0];
    return `<div style="display: flex; gap: 16px"><div style="display: flex; flex-direction: column; align-items: center">${ic}${ln}</div><div style="${tx}">${T[i]}<div style="${sb}">${l}</div></div></div>`}).join('');
}
function cards(){
  return ['A','B'].map(k=>{
    const g=k==='A'?st.gA:st.gB,p=k==='A'?st.pa:st.pb;
    const run=(k==='A'&&st.ph===0)||(k==='B'&&st.ph===2),done=(k==='A'&&st.ph>0)||(k==='B'&&st.ph===3);
    const v={svg:sv(k,60,48),name:NM[k],t:g,o:done?g:Math.floor(g*p),p:done?100:Math.floor(p*100),c:done?'#1F7A52':'#E3C9AE'};
    if(run)return fill(D.RC,v);
    v.badge=done?'<div style="display: flex; align-items: center; gap: 8px; background: #E3F3EA; color: #14583A; font-size: 15px; font-weight: 600; border-radius: 999px; padding: 8px 18px"><svg width="16" height="16" viewBox="0 0 16 16" aria-hidden="true"><path d="M3 8.5l3.2 3.2L13 4.8" fill="none" stroke="#14583A" stroke-width="2.5" stroke-linecap="round" stroke-linejoin="round"></path></svg> Selesai </div>':'<div style="display: flex; align-items: center; gap: 8px; background: #F3E6D6; color: #6B5444; font-size: 15px; font-weight: 600; border-radius: 999px; padding: 8px 18px">Menunggu</div>';
    return fill(D.DC,v)}).join('');
}
const A={
  'pick:A':()=>{if(!KC.A)st.k='A'},'pick:B':()=>{if(!KC.B)st.k='B'},'pick:M':()=>{if(!KC.A&&!KC.B)st.k='M'},
  next1:()=>{if(st.k)go(st.k==='M'?'s3':'s2')},back2:()=>go('s1'),next2:()=>go('s4'),
  dec:()=>{st.gs=String(dn(st.gs));st.g=+st.gs},inc:()=>{st.gs=String(up(st.gs));st.g=+st.gs},
  decA:()=>{st.gsA=String(dn(st.gsA));st.gA=+st.gsA},incA:()=>{const n=up(st.gsA);if(n+st.gB<=400){st.gsA=String(n);st.gA=n}},
  decB:()=>{st.gsB=String(dn(st.gsB));st.gB=+st.gsB},incB:()=>{const n=up(st.gsB);if(n+st.gA<=400){st.gsB=String(n);st.gB=n}},
  back4:()=>{batalBuat();bersihkan();st.no=null;go(st.k==='M'?'s3':'s2')},pay:()=>buat(),cancel:()=>go('s9'),
  paid:async()=>{try{await tulis('pesananAktif/status','sudah_dibayar')}catch(e){console.error('Gagal menandai pembayaran:',e);go('s11');return}go(st.k==='M'?'s7':'s6')},
  home:()=>{bersihkan();batalBuat();st.no=null;st.alasan='';st.k=null;st.g=100;st.gA=100;st.gB=150;st.gs='100';st.gsA='100';st.gsB='150';go('s1')},retry:()=>go('s4')
};
document.addEventListener('click',e=>{const b=e.target.closest('[data-a]');if(!b)return;const a=b.dataset.a;if(!A[a])return;A[a]();if(!tm||st.scr==='s5')draw()});
document.addEventListener('input',e=>{
  const id=e.target.id,m={gram:['gs','g'],gramA:['gsA','gA'],gramB:['gsB','gB']}[id];
  if(!m)return;
  const val=e.target.value,pos=e.target.selectionStart;
  st[m[0]]=val;st[m[1]]=cek(val)?0:parseInt(val,10);
  draw();
  const n=document.getElementById(id);if(n){n.focus();n.setSelectionRange(pos,pos)}
});
function fit(){const s=Math.min(innerWidth/1440,innerHeight/900);$.style.transform=`scale(${s})`;$.style.left=(innerWidth-1440*s)/2+'px';$.style.top=(innerHeight-900*s)/2+'px'}
addEventListener('resize',fit);fit();
const H={'#error':'s11','#timeout':'s10','#batal':'s9','#ditolak':'s12'};
const refresh=()=>{
  if(st.scr!=='s1')return;
  if((st.k==='A'&&KC.A)||(st.k==='B'&&KC.B)||(st.k==='M'&&(KC.A||KC.B)))st.k=null;
  draw();
};
let mulai=false;
const awal=()=>{mulai=true;go(H[location.hash]||'s1')};
try{
  const u=await ready;
  console.log('Firebase siap. UID pembeli:',u.uid);
  st.uid=u.uid;
  await bersihkan(); // sisa pesanan lama milik browser ini
  dengar('produk',v=>{
    if(!v||!v.A||!v.B){console.error('Data produk belum ada di Firebase. Import seed.json dulu.');go('s11');return}
    for(const k of ['A','B']){PR[k]=v[k].harga;NR[k]=v[k].nama;NM[k]=esc(v[k].nama);DS[k]=esc(v[k].deskripsi)}
    mulai?refresh():awal();
  },e=>{console.error('Gagal membaca produk:',e);go('s11')});
  dengar('penghitung/nomor',v=>{st.n=(v||0)+1;if(st.scr==='s4'&&!st.menunggu&&!st.no)draw()});
  dengar('pesananAktif',v=>{
    if(!v||!st.no||v.uid!==st.uid||v.nomor!==trx())return;
    if(st.menunggu){
      if(v.status==='disetujui'){clearTimeout(st.tmo);st.menunggu=false;go('s5')}
      else if(v.status==='ditolak'){clearTimeout(st.tmo);st.menunggu=false;console.warn('Pesanan ditolak:',v.alasan||'');st.alasan=v.alasan||'';go('s12')}
      return;
    }
    if(st.scr!=='s6'&&st.scr!=='s7')return;
    if(v.status==='selesai'){go('s8');return}
    if(v.status==='gagal'){console.error('Penakaran gagal:',v.pesan||'');go('s11');return}
    const pr=(v.progres||0)/100;
    if(st.scr==='s6'){st.p=pr}
    else if(v.tahap==='B'){st.ph=2;st.pa=1;st.pb=pr}
    else{st.ph=0;st.pa=pr;st.pb=0}
    draw();
  });
  dengar('stok/A/terkunci',v=>{KC.A=v===true;if(mulai)refresh()});
  dengar('stok/B/terkunci',v=>{KC.B=v===true;if(mulai)refresh()});
}catch(e){console.error('Gagal terhubung ke Firebase:',e);go('s11')}
addEventListener('hashchange',()=>{if(H[location.hash])go(H[location.hash])});