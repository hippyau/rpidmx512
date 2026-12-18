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
                        <option value="off">Off · sACN</option>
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
                <div class="calibration"></div>
                <div class="row">
                    <small role="status" style="flex:1"></small>
                    <button type="button" class="revert">Revert</button>
                </div>
                <div class="row"><label>Panel output</label>
                    <output></output><button type="button" class="refresh">Refresh</button>
                </div>
            `);
            const status = form.querySelector('[role="status"]');
            const controls = form.querySelector(".calibration");
            const sliders = [
                ["panel_brightness", "Brightness (%)", 1, 100],
                ["panel_gamma_tenths", "Gamma", 10, 30],
                ["panel_red_gain", "Red gain (%)", 0, 100],
                ["panel_green_gain", "Green gain (%)", 0, 100],
                ["panel_blue_gain", "Blue gain (%)", 0, 100]
            ].map(([key, label, min, max]) => {
                const factor = key === "panel_gamma_tenths" ? 10 : 1;
                const row = document.createElement("div");
                row.className = "row";
                row.innerHTML = `
                    <label for="${key}">${label}</label>
                    <input id="${key}" type="range" min="${min}" max="${max}"
                        style="flex:1;min-width:50px;max-width:320px">
                    <input aria-label="${label} value" type="number" min="${min/factor}"
                        max="${max/factor}" step="${1/factor}" required style="width:60px;margin-left:8px">`;
                controls.appendChild(row);
                const [slider, number] = row.querySelectorAll("input");
                function set(value) {
                    slider.value = value;
                    number.value = (value / factor).toFixed(factor === 10 ? 1 : 0);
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

            const values = () => Object.fromEntries(sliders.map(({key, slider}) => [key, slider.valueAsNumber]));
            const pattern = form.querySelector("#panel_pattern");
            const resume = form.querySelector(".resume");
            const output = form.querySelector("output");
            const showState = data => {
                if (!data) {
                    output.textContent = "Unavailable";
                    return;
                }
                pattern.value = data.panel_pattern;
                const source = pattern.value === "off" ? data.panel_state : "Test · sACN " + data.panel_state;
                output.textContent = source + " (peak " + data.panel_peak + "/255)";
            };
            async function selectPattern(name) {
                pattern.disabled = resume.disabled = true;
                const ok = await postJSON("action/pattern", {panel_pattern: name});
                const data = await getJSON(path);
                showState(data);
                if (!ok || !data || data.panel_pattern !== name) output.textContent = "Pattern unconfirmed · Refresh";
                pattern.disabled = resume.disabled = false;
            }
            pattern.onchange = () => selectPattern(pattern.value);
            resume.onclick = () => selectPattern("off");
            const showSaved = data => {
                status.textContent = data.panel_preview ? "Live preview · Save to keep changes" : "Using saved calibration";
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
                    status.textContent = ok ? "Live preview · Save to keep changes" : "Preview failed · Try again";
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
                    if (!data || data.panel_preview || (save && sliders.some(({key}) => data[key] !== calibration[key]))) {
                        status.textContent = save ? "Save unconfirmed · Try again" : "Revert failed · Try again";
                        return;
                    }
                    sliders.forEach(({key, set}) => set(data[key]));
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
