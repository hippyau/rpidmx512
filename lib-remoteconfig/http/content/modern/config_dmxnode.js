window.dmxnode = {
    init: async function(path, name) {
        const json = await getJSON(path);
        if (!json) return;

        const suffixes = ["a", "b", "c", "d"].filter(function(suffix) {
            return json["label_port_" + suffix] !== undefined ||
                json["universe_port_" + suffix] !== undefined ||
                json["direction_port_" + suffix] !== undefined ||
                json["merge_mode_port_" + suffix] !== undefined;
        });

        const div = document.createElement("div");
        div.className = "card";

        div.innerHTML = `
            <h2>${name}</h2>
            <form>
                <div class="row">
                    <label>Node name</label>
                    <input data-key="node_name" maxlength="64" pattern="[ -~]{1,64}" required>
                </div>

                <div class="row">
                    <label>Failsafe</label>
                    <select data-key="failsafe">
                        <option value="hold">Hold</option>
                        <option value="on">On</option>
                        <option value="off">Off</option>
                        <option value="playback">Playback</option>
                    </select>
                </div>

                <div class="row checkbox">
                    <label>Disable merge timeout</label>
                    <input data-key="disable_merge_timeout" type="checkbox">
                </div>

                <div class="ports-container"></div>

                <div class="row">
                    <label></label>
                    <button type="submit">Save</button>
                </div>
            </form>
        `;

        const isPanel = json.panel_brightness !== undefined;
        const form = div.querySelector("form");
        if (isPanel) {
            const dual = json.panel_independent !== undefined;
            const positions = json.panel_wiring & 8 ? ["Left", "Right"] : ["Top", "Bottom"];
            if (json.panel_wiring & 1) positions.reverse();
            const nodeName = form.querySelector('[data-key="node_name"]');
            nodeName.required = false;
            nodeName.maxLength = 63;
            const mode = form.querySelector('[data-key="failsafe"]');
            mode.replaceChildren(new Option("Hold last frame", "hold"),
                                 new Option("Blackout", "off"));
            mode.parentElement.insertAdjacentHTML("afterend", `
                <div class="row"><label>Signal loss</label>
                    <span>After ${json.failsafe_timeout_ms / 1000} s without data or on stream termination</span>
                </div>
                <div class="row">
                    <label for="panel_pattern">Test pattern</label>
                    <select id="panel_pattern">
                        <option value="off">Off \u00b7 sACN</option>
                        ${dual ? '<option value="match">Panel matching (grey + RGB)</option>' : ""}
                        <optgroup label="Panel matching - solid grey">
                            <option value="grey25">25% grey (shadows)</option>
                            <option value="grey50">50% grey (midtones)</option>
                            <option value="grey75">75% grey (highlights)</option>
                        </optgroup>
                        <option value="bars">Colour bars</option>
                        <option value="grey">Greyscale ramp</option>
                        <option value="ramps">RGB + grey ramps</option>
                        <option value="grid">8-pixel grid</option>
                        <option value="checker">Checkerboard</option>
                        <option value="red">Red</option>
                        <option value="green">Green</option>
                        <option value="blue">Blue</option>
                        <option value="sweep">Moving line</option>
                    </select>
                    <button type="button" class="resume">Return to sACN</button>
                </div>
                <h3>Live calibration</h3>
                ${dual ? `
                    <div class="row">
                        <label for="panel_independent">Adjust separately</label>
                        <input type="checkbox" id="panel_independent">
                        <span>When off, both use panel 1 settings.</span>
                    </div>
                    <h4 class="first-panel"></h4>` : ""}
                <div class="calibration"></div>
                ${dual ? `<div class="second-panel">
                    <div class="row">
                        <h4>Panel 2 &middot; ${positions[1]}</h4>
                        <button type="button" class="copy-panel">Copy panel 1</button>
                    </div>
                    <div class="calibration2"></div>
                </div>` : ""}
                <div class="row">
                    <small role="status" style="flex:1"></small>
                    <button type="button" class="revert">Revert</button>
                </div>
                <div class="row"><label>Panel output</label>
                    <output></output><button type="button" class="refresh">Refresh</button>
                </div>
            `);
            const status = form.querySelector('[role="status"]');
            function makeSliders(controls, second) {
                return [
                    ["panel_brightness", "Brightness (%)", 1, 100],
                    ["panel_gamma_tenths", "Gamma", 10, 30],
                    ["panel_red_gain", "Red gain (%)", 0, 100],
                    ["panel_green_gain", "Green gain (%)", 0, 100],
                    ["panel_blue_gain", "Blue gain (%)", 0, 100]
                ].map(([key, label, min, max]) => {
                    const gamma = key === "panel_gamma_tenths";
                    const factor = gamma ? 100 : 10;
                    key = gamma ? "panel_gamma_hundredths" : key + "_tenths";
                    min *= 10;
                    max *= 10;
                    if (second) key = key.replace("panel_", "panel2_");
                    const row = document.createElement("div");
                    row.className = "row";
                    row.innerHTML = `
                        <label for="${key}">${label}</label>
                        <input id="${key}" type="range" min="${min}" max="${max}"
                            style="flex:1;min-width:50px;max-width:320px">
                        <input aria-label="${label} value" type="number" min="${min/factor}"
                            max="${max/factor}" step="${1/factor}" required style="width:76px;margin-left:8px">`;
                    controls.appendChild(row);
                    const [slider, number] = row.querySelectorAll("input");
                    function set(value) {
                        slider.value = value;
                        number.value = (value / factor).toFixed(gamma ? 2 : 1);
                        slider.setAttribute("aria-valuetext", number.value);
                    }
                    set(json[key]);
                    slider.oninput = () => {
                        set(slider.valueAsNumber);
                        preview();
                    };
                    number.oninput = () => {
                        if (!number.validity.valid) return;
                        slider.value = Math.round(number.valueAsNumber * factor);
                        slider.setAttribute("aria-valuetext", number.value);
                        preview();
                    };
                    return { key, slider, set };
                });
            }
            const sliders = makeSliders(form.querySelector(".calibration"), false);
            const second = dual ? makeSliders(form.querySelector(".calibration2"), true) : [];
            const independent = form.querySelector("#panel_independent");
            let hasSecond = !!json.panel_independent;
            function copyFirst() {
                second.forEach(({set}, i) => set(sliders[i].slider.valueAsNumber));
            }
            function showPanels() {
                if (!dual) return;
                form.querySelector(".first-panel").textContent = independent.checked
                    ? "Panel 1 \u00b7 " + positions[0] : "Both panels";
                form.querySelector(".second-panel").hidden = !independent.checked;
                if (!independent.checked) second.forEach(({slider, set}) => set(slider.valueAsNumber));
            }
            if (dual) {
                independent.checked = !!json.panel_independent;
                showPanels();
                independent.onchange = () => {
                    if (independent.checked && !hasSecond) {
                        copyFirst();
                        hasSecond = true;
                    }
                    showPanels();
                    preview();
                };
                form.querySelector(".copy-panel").onclick = () => { copyFirst(); preview(); };
            }
            function values() {
                const fields = dual && independent.checked ? sliders.concat(second) : sliders;
                const result = Object.fromEntries(fields.map(({key, slider}) => [key, slider.valueAsNumber]));
                if (dual) result.panel_independent = Number(independent.checked);
                return result;
            }
            const pattern = form.querySelector("#panel_pattern");
            const resume = form.querySelector(".resume");
            const output = form.querySelector("output");
            const showState = data => {
                if (!data) {
                    output.textContent = "Unavailable";
                    return;
                }
                pattern.value = data.panel_pattern;
                const source = pattern.value === "off" ? data.panel_state : "Test \u00b7 sACN " + data.panel_state;
                output.textContent = source + " (peak " + data.panel_peak + "/255)";
            };
            async function selectPattern(name) {
                pattern.disabled = resume.disabled = true;
                const ok = await postJSON("action/pattern", {panel_pattern: name});
                const data = await getJSON(path);
                showState(data);
                if (!ok || !data || data.panel_pattern !== name) output.textContent = "Pattern unconfirmed \u00b7 Refresh";
                pattern.disabled = resume.disabled = false;
            }
            pattern.onchange = () => selectPattern(pattern.value);
            resume.onclick = () => selectPattern("off");
            const showSaved = data => {
                status.textContent = data.panel_preview ? "Live preview \u00b7 Save to keep changes" : "Using saved calibration";
            };
            showState(json);
            showSaved(json);
            form.querySelector(".refresh").onclick = async () => showState(await getJSON(path));

            // Keep at most one request on the wire and one pending snapshot.
            let timer, sending, dirty = false;
            function preview() {
                dirty = true;
                if (timer || sending) return;
                timer = setTimeout(async () => {
                    timer = null;
                    dirty = false;
                    sending = postJSON("action/panel", values());
                    const ok = await sending;
                    sending = null;
                    status.textContent = ok ? "Live preview \u00b7 Save to keep changes" : "Preview failed \u00b7 Try again";
                    if (dirty) preview();
                }, 50);
            }

            async function finish(save) {
                clearTimeout(timer);
                timer = null;
                dirty = false;
                const calibration = values();
                const settings = save ? {
                    ...calibration, node_name: nodeName.value, failsafe: mode.value,
                    disable_merge_timeout: form.querySelector('[data-key="disable_merge_timeout"]').checked
                } : {};
                const fields = form.querySelectorAll("input,select,button");
                fields.forEach(el => el.disabled = true);
                try {
                    if (sending) await sending;
                    const ok = await postJSON(save ? path : "action/panel", settings);
                    const data = ok && await getJSON(path);
                    if (!data || data.panel_preview || (save && Object.keys(calibration).some(key => data[key] !== calibration[key]))) {
                        status.textContent = save ? "Save unconfirmed \u00b7 Try again" : "Revert failed \u00b7 Try again";
                        return;
                    }
                    sliders.concat(second).forEach(({key, set}) => set(data[key]));
                    if (dual) independent.checked = hasSecond = !!data.panel_independent;
                    showPanels();
                    if (save) fillDataKeys(div, data);
                    showState(data);
                    showSaved(data);
                } finally {
                    fields.forEach(el => el.disabled = false);
                }
            }
            form.querySelector(".revert").onclick = () => finish(false);
            form.onsubmit = event => {
                event.preventDefault();
                finish(true);
            };
        }

        const portsContainer = div.querySelector(".ports-container");

        for (let i = 0; i < suffixes.length; i++) {
            const suffix = suffixes[i];
            const row = document.createElement("div");
            row.className = "row";

            const label = document.createElement("label");
            label.textContent = "Port " + suffix.toUpperCase();
            row.appendChild(label);

            if (json["label_port_" + suffix] !== undefined) {
                const input = document.createElement("input");
                input.dataset.key = "label_port_" + suffix;
                input.maxLength = 18;
                input.pattern = "[ -~]{1,18}";
                input.required = true;
                row.appendChild(input);
            }

            if (json["universe_port_" + suffix] !== undefined) {
                const input = document.createElement("input");
                input.dataset.key = "universe_port_" + suffix;
                input.type = "number";
                input.min = "0";
                input.max = "32768";
                row.appendChild(input);
            }

            if (json["direction_port_" + suffix] !== undefined) {
                const select = document.createElement("select");
                select.dataset.key = "direction_port_" + suffix;
                select.innerHTML = "<option value='output'>output</option><option value='input'>input</option><option value='disable'>disable</option>";
                row.appendChild(select);
            }

            if (json["merge_mode_port_" + suffix] !== undefined) {
                const select = document.createElement("select");
                select.dataset.key = "merge_mode_port_" + suffix;
                select.innerHTML = "<option value='htp'>htp</option><option value='ltp'>ltp</option>";
                row.appendChild(select);
            }

            portsContainer.appendChild(row);
        }

        document.getElementById("modules").appendChild(div);
        if (!isPanel) {
            form.onsubmit = event => {
                event.preventDefault();
                saveDataKeyForm(path, div);
            };
        }

        fillDataKeys(div, json);
    }
};
