const portrait = matchMedia('(orientation: portrait)');
const phone = document.querySelector('#telefono');
const controls = [...phone.querySelectorAll('button')];
const photos = ['mare','monti','deserto'];
let photo = 0, selected = 0;
const audio = phone.querySelector('audio');
const picker = phone.querySelector('input');
let trackUrl;
controls[0].onclick = () => {
 if (!trackUrl) picker.click();
 else if (audio.paused) audio.play().catch(()=>{});
 else audio.pause();
};
picker.onchange = () => {
 const file = picker.files[0];
 if (!file) return;
 if (trackUrl) URL.revokeObjectURL(trackUrl);
 audio.src = trackUrl = URL.createObjectURL(file);
 phone.querySelector('strong').textContent = file.name;
 audio.play().catch(()=>{});
};
audio.onplay = () => phone.querySelector('small').textContent = 'In riproduzione · Pausa';
audio.onpause = () => phone.querySelector('small').textContent = 'Riproduci';
audio.onerror = () => {phone.querySelector('small').textContent='Scegli un altro brano';URL.revokeObjectURL(trackUrl);trackUrl=null;picker.value=''};
controls[1].onclick = () => {
 photo = (photo+1)%photos.length;
 phone.querySelector('img').src='immagini/'+photos[photo]+'.jpg';
};
controls.slice(2).forEach((button,index)=>{
 button.onclick=()=>{
  if(button.id==='chiama'){
   const handler=window.webkit?.messageHandlers?.telefono;
   if(handler)handler.postMessage('apri');
   else {dialog.querySelector('p').textContent='Apri il tastierino nella finestra 78P01.';dialog.showModal()}
   return;
  }
  if(index===1){controls[1].click();return}
  if(index===2){controls[0].click();return}
  dialog.querySelector('p').textContent=index===0?'La libreria giochi è vuota.':'78P01psp · Informazioni sul sistema';
  dialog.showModal();
 };
});
function portraitControl(action){
 if(action==='open'){controls[selected].click();return}
 if(action==='back')selected=0;
 else if(action==='up')selected=selected>=2?1:0;
 else if(action==='down')selected=Math.min(selected+1,selected>=2?selected:2);
 else if(selected>=2)selected=2+(selected-2+(action==='right'?1:controls.length-3))%(controls.length-2);
 controls.forEach((button,i)=>button.classList.toggle('selezionato',i===selected));
 controls[selected].focus({preventScroll:true});
}
controls.forEach((button,i)=>button.onfocus=()=>{selected=i;controls.forEach(b=>b.classList.remove('selezionato'))});
