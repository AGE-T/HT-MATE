(() => {
  'use strict';
  const api = window.__TAURI__;
  const invoke = api?.core?.invoke;
  const listen = api?.event?.listen;
  const $ = (id) => document.getElementById(id);
  const triggers = [
    ['rotate_right', 'Rotate clockwise'], ['rotate_left', 'Rotate counter-clockwise'],
    ['press', 'Single press'], ['double_press', 'Double press'], ['triple_press', 'Triple press'],
    ['long_press', 'Long press'], ['press_rotate_right', 'Hold + rotate right'], ['press_rotate_left', 'Hold + rotate left']
  ];
  const actionOptions = [
    ['none','Do nothing'],['volume_up','Volume up'],['volume_down','Volume down'],['mute','Toggle mute'],
    ['mic_mute_toggle','Microphone mute'],['media_play_pause','Play / pause'],['media_next','Next track'],
    ['media_prev','Previous track'],['scroll_up','Scroll up'],['scroll_down','Scroll down'],
    ['key','Keyboard shortcut'],['macro','Keyboard macro'],['launch','Launch app / URL']
  ];
  const defaults = {
    schema_version:1,
    timing:{multi_click_ms:250,long_press_ms:500,rotate_sensitivity:1.0},
    led:{mode:'volume',brightness:1,fade_delay:1,fade_speed:1,pulse_speed:255,flash_on_ms:200,flash_off_ms:800},
    start_with_windows:false,
    profiles:{default:{
      rotate_right:{action:'volume_up',amount:0.04},rotate_left:{action:'volume_down',amount:0.04},press:{action:'mute'},
      double_press:{action:'media_play_pause'},triple_press:{action:'media_next'},long_press:{action:'mic_mute_toggle'},
      press_rotate_right:{action:'scroll_down',amount:3},press_rotate_left:{action:'scroll_up',amount:3}
    }}
  };
  let config = structuredClone(defaults);
  let selectedProfile = 'default';
  let dirty = false;
  let connected = false;
  let paused = false;
  let startupEnabled = null;

  function markDirty() { dirty = true; $('save-state').textContent = 'Unsaved changes'; }
  async function send(payload, options = {}) {
    if (!invoke) {
      if (!options.quiet) log('Tauri bridge unavailable', 'warning');
      return false;
    }
    try {
      await invoke('engine_send', {message: JSON.stringify(payload)});
      return true;
    } catch (e) {
      if (!options.quiet) log(String(e), 'error');
      return false;
    }
  }
  function log(message, kind='info') {
    const box = $('activity-log');
    const empty = box.querySelector('.empty-log'); if (empty) empty.remove();
    const line = document.createElement('div'); line.className = 'activity-line';
    const time = document.createElement('span'); time.className = 'time'; time.textContent = new Date().toLocaleTimeString();
    const tag = document.createElement('span'); tag.className = 'kind'; tag.textContent = `  ${kind.toUpperCase()}  `;
    const value = document.createElement('span'); value.textContent = message;
    line.append(time, tag, value); box.append(line); box.scrollTop = box.scrollHeight;
    while (box.children.length > 120) box.firstChild.remove();
  }
  function setStatus(state, message='') {
    const dot = $('status-dot'), engineDot = $('engine-dot');
    if (state === 'connected') connected = true;
    else if (state === 'searching' || state === 'disconnected' || state === 'stopped') connected = false;
    dot.className = 'status-dot' + (connected ? ' good' : (state.includes('error') ? ' bad' : ''));
    engineDot.className = 'status-dot' + (state === 'engine_stopped' || state === 'engine_start_failed' ? ' bad' : ' good');
    $('device-status').textContent = message || (state === 'paused' ? 'PowerMate paused' : connected ? 'Connected' : state === 'searching' ? 'Searching for device' : state);
    $('engine-status').textContent = state === 'engine_start_failed' ? 'Engine error' : state === 'engine_stopped' ? 'Restarting engine' : paused || state === 'paused' ? 'Paused' : 'Native engine active';
    $('usb-state').textContent = connected ? 'Connected' : state === 'disconnected' ? 'Reconnecting' : 'Searching';
    $('usb-state').className = 'pill ' + (connected ? 'good' : 'neutral');
    $('usb-detail').textContent = message || (connected ? 'WinUSB interface is available.' : 'The settings window remains available while the device is offline.');
    $('footer-status').textContent = connected ? (paused ? 'Device connected · Paused' : 'Device connected') : 'Waiting for PowerMate';
    $('pause-engine').textContent = paused ? 'Resume' : 'Pause';
  }
  function renderProfiles() {
    const host = $('profile-list'); host.replaceChildren();
    for (const name of Object.keys(config.profiles || {default:{}})) {
      const b = document.createElement('button'); b.className = 'profile-item' + (name === selectedProfile ? ' active' : '');
      const dot = document.createElement('span'); dot.className = 'profile-dot';
      const label = document.createElement('span'); label.textContent = name === 'default' ? 'Default profile' : name;
      b.append(dot,label); b.addEventListener('click', () => { selectedProfile=name; renderProfiles(); renderBindings(); }); host.append(b);
    }
  }
  function createParameter(action, data, trigger) {
    const wrap = document.createElement('div'); wrap.className = 'params';
    if (action === 'volume_up' || action === 'volume_down' || action === 'scroll_up' || action === 'scroll_down') {
      const input = document.createElement('input'); input.type='number'; input.step=action.startsWith('volume')?'0.01':'1'; input.min='0'; input.value=data.amount ?? (action.startsWith('volume')?0.04:3); input.setAttribute('aria-label','Amount');
      input.addEventListener('input', () => { setBinding(trigger, {action,amount:Number(input.value)}); markDirty(); }); wrap.append(input);
    } else if (action === 'key') {
      const input = document.createElement('input'); input.type='text'; input.placeholder='ctrl+shift+n'; input.value=data.keys || ''; input.addEventListener('input',()=>{setBinding(trigger,{action,keys:input.value});markDirty();}); wrap.append(input);
    } else if (action === 'macro') {
      const input = document.createElement('input'); input.type='text'; input.placeholder='ctrl+c, alt+tab, ctrl+v';
      input.value = Array.isArray(data.sequence) ? data.sequence.join(', ') : '';
      input.addEventListener('input', () => {
        const sequence = input.value.split(',').map(part => part.trim()).filter(Boolean).slice(0, 3);
        setBinding(trigger, {action, sequence}); markDirty();
      }); wrap.append(input);
    } else if (action === 'launch') {
      const input = document.createElement('input'); input.type='text'; input.placeholder='Application path or URL'; input.value=data.path || ''; input.addEventListener('input',()=>{setBinding(trigger,{action,path:input.value});markDirty();}); wrap.append(input);
    } else {
      const hint=document.createElement('span'); hint.className='empty-param'; hint.textContent='No parameters'; wrap.append(hint);
    }
    return wrap;
  }
  function setBinding(trigger, binding) {
    config.profiles ||= {}; config.profiles[selectedProfile] ||= {};
    if (binding.action === 'none' && selectedProfile === 'default') delete config.profiles[selectedProfile][trigger];
    else config.profiles[selectedProfile][trigger] = binding;
  }
  function getBinding(trigger) {
    const own=config.profiles?.[selectedProfile]?.[trigger];
    if (own) return own;
    if (selectedProfile !== 'default') return config.profiles?.default?.[trigger] || {action:'none'};
    return {action:'none'};
  }
  function renderBindings() {
    const host=$('bindings'); host.replaceChildren();
    for (const [trigger, description] of triggers) {
      const row=document.createElement('div'); row.className='binding-row';
      const name=document.createElement('div'); name.className='trigger'; name.textContent=trigger; const small=document.createElement('small'); small.textContent=description; name.append(small);
      const select=document.createElement('select'); select.setAttribute('aria-label',`${trigger} action`);
      for (const [value,label] of actionOptions) { const option=document.createElement('option'); option.value=value; option.textContent=label; select.append(option); }
      const binding=getBinding(trigger); select.value=binding.action || 'none';
      let params=createParameter(select.value,binding,trigger);
      select.addEventListener('change',()=>{const value=select.value;const next={action:value};setBinding(trigger,next);const replacement=createParameter(value,next,trigger);params.replaceWith(replacement);params=replacement;markDirty();});
      row.append(name,select,params); host.append(row);
    }
  }
  function setPage(name) {
    document.querySelectorAll('.tab').forEach(b=>b.classList.toggle('active',b.dataset.page===name));
    document.querySelectorAll('.page').forEach(p=>p.classList.toggle('active',p.id===`page-${name}`));
    $('page-title').textContent=name[0].toUpperCase()+name.slice(1);
  }
  function loadControls() {
    $('led-mode').value=config.led?.mode || 'volume';
    $('led-brightness').value=config.led?.brightness ?? 1; $('led-brightness-value').textContent=`${Math.round((config.led?.brightness??1)*100)}%`;
    $('led-pulse').value=config.led?.pulse_speed??255; $('led-pulse-value').textContent=String(config.led?.pulse_speed??255);
    $('led-fade-delay').value=config.led?.fade_delay??1; $('led-fade-speed').value=config.led?.fade_speed??1;
    $('led-flash-on').value=config.led?.flash_on_ms??200; $('led-flash-off').value=config.led?.flash_off_ms??800;
    $('multi-click').value=config.timing?.multi_click_ms??250; $('long-press').value=config.timing?.long_press_ms??500;
    $('rotation-sensitivity').value=config.timing?.rotate_sensitivity??1; $('rotation-sensitivity-value').textContent=`${Number(config.timing?.rotate_sensitivity??1).toFixed(1)}×`;
    $('startup').checked=startupEnabled === null ? !!config.start_with_windows : startupEnabled;
  }
  function collectControls() {
    config.led={...(config.led||{}),mode:$('led-mode').value,brightness:Number($('led-brightness').value),pulse_speed:Number($('led-pulse').value),fade_delay:Number($('led-fade-delay').value),fade_speed:Number($('led-fade-speed').value),flash_on_ms:Number($('led-flash-on').value),flash_off_ms:Number($('led-flash-off').value)};
    config.timing={...(config.timing||{}),multi_click_ms:Number($('multi-click').value),long_press_ms:Number($('long-press').value),rotate_sensitivity:Number($('rotation-sensitivity').value)};
  }
  async function save() {
    collectControls();
    const ok = await send({type:'set_config',config});
    if (ok) { dirty=false; $('save-state').textContent='All changes saved'; log('Configuration saved','save'); }
    else { dirty=true; $('save-state').textContent='Save failed'; }
  }
  function setConfig(next) { config=structuredClone(next); renderProfiles(); renderBindings(); loadControls(); dirty=false; $('save-state').textContent='All changes saved'; }

  document.querySelectorAll('.tab').forEach(b=>b.addEventListener('click',()=>setPage(b.dataset.page)));
  $('save').addEventListener('click',save);
  async function togglePause() {
    const next = !paused;
    const ok = await send({type:'command',command:next?'pause':'resume'});
    if (ok) { paused = next; $('pause-engine').textContent = paused ? 'Resume' : 'Pause'; if (paused) setStatus('paused','PowerMate paused'); }
  }
  $('pause-engine').addEventListener('click',()=>{void togglePause();});
  $('reload').addEventListener('click',()=>{void send({type:'get_config'});});
  $('test-led').addEventListener('click',()=>{collectControls();void send({type:'set_config',config}).then(ok=>{if(ok){void send({type:'test_led',brightness:config.led.brightness});log('LED preview requested','led');}});});
  $('clear-log').addEventListener('click',()=>$('activity-log').replaceChildren());
  $('add-profile').addEventListener('click',()=>{const name=prompt('Enter the application executable name, for example chrome.exe');if(!name)return;const key=name.trim().toLowerCase();if(!key)return;config.profiles[key] ||= {};selectedProfile=key;renderProfiles();renderBindings();markDirty();});
  $('led-brightness').addEventListener('input',()=>{$('led-brightness-value').textContent=`${Math.round(Number($('led-brightness').value)*100)}%`;markDirty();});
  $('led-pulse').addEventListener('input',()=>{$('led-pulse-value').textContent=$('led-pulse').value;markDirty();});
  $('rotation-sensitivity').addEventListener('input',()=>{$('rotation-sensitivity-value').textContent=`${Number($('rotation-sensitivity').value).toFixed(1)}×`;markDirty();});
  document.querySelectorAll('#page-led input,#page-led select,#page-timing input').forEach(el=>el.addEventListener('change',markDirty));
  $('startup').addEventListener('change',async()=>{const previous=startupEnabled ?? !$('startup').checked;try{await invoke('set_startup_enabled',{enabled:$('startup').checked});startupEnabled=$('startup').checked;config.start_with_windows=startupEnabled;await send({type:'set_config',config});log(`Start with Windows ${startupEnabled?'enabled':'disabled'}`,'system');}catch(e){log(String(e),'error');$('startup').checked=previous;}});
  $('install-driver').addEventListener('click',async()=>{try{await invoke('launch_driver_setup');log('Zadig driver setup opened. Select Griffin PowerMate 077D:0410 and choose WinUSB.','system');}catch(e){log(String(e),'error');}});

  async function initializeRuntime() {
    // Tauri's listen() is asynchronous. Wait until every listener is installed
    // before requesting the engine snapshot, otherwise the response can be lost.
    if (listen) {
      try {
        await Promise.all([
          listen('engine-event', event => {
            const p = event.payload || {};
            if (p.type === 'status') setStatus(p.state || 'unknown', p.message || '');
            else if (p.type === 'config') setConfig(p.config || defaults);
            else if (p.type === 'config_saved') {
              dirty = false;
              $('save-state').textContent = 'All changes saved';
            } else if (p.type === 'gesture' || p.type === 'knob_event') {
              log(`${p.trigger}${p.amount ? ` ${p.amount > 0 ? '+' : ''}${p.amount}` : ''} [${p.process || 'desktop'}] → ${p.action || 'none'}`, 'input');
            } else if (p.type === 'warning') {
              log(p.message || 'Engine warning', 'warning');
            } else if (p.type === 'error' || p.type === 'protocol_error') {
              log(p.message || 'IPC error', 'error');
            } else if (p.type === 'host' && p.state === 'engine_started') {
              log('Native engine process started', 'system');
            }
          }),
          listen('engine-log', event => log(String(event.payload), 'engine')),
          listen('tray-action', event => {
            if (event.payload === 'toggle-pause') void togglePause();
          })
        ]);
      } catch (e) {
        log(`Could not register native event listeners: ${String(e)}`, 'error');
      }
    }

    if (invoke) {
      try {
        startupEnabled = !!(await invoke('is_startup_enabled'));
        $('startup').checked = startupEnabled;
      } catch (e) {
        log(`Could not read Windows startup setting: ${String(e)}`, 'warning');
      }

      // The engine is supervised by Rust and may need a moment to spawn.
      // Retry quietly; report one useful error only if it never becomes ready.
      for (let attempt = 0; attempt < 30; attempt++) {
        if (await send({type: 'get_config'}, {quiet: true})) return;
        await new Promise(resolve => setTimeout(resolve, 500));
      }
      log('Native engine did not become ready. Check the application log.', 'error');
    } else {
      log('Preview mode: Tauri runtime is not available', 'warning');
    }
  }

  renderProfiles();
  renderBindings();
  loadControls();
  void initializeRuntime();
})();
