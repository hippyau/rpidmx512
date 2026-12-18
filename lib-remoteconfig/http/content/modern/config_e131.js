window.e131 = {
    init: async function(path, name) {
        const json = await getJSON(path);
        if (!json) return;

        if (json.start_universe !== undefined) {
            const div = document.createElement("div");
            div.className = "card";
            div.innerHTML = `
                <h2></h2>
                <form>
                    <div class="row">
                        <label for="panels">Display</label>
                        <select id="panels">
                            <option value="1">64 &times; 32 &middot; Single</option>
                            <option value="2">64 &times; 64 &middot; Two stacked</option>
                            <option value="3">64 &times; 64 &middot; Side by side</option>
                        </select>
                    </div>
                    <div class="wiring">
                        <div class="row">
                            <label for="first_panel">First connected</label>
                            <select id="first_panel">
                                <option value="0">Top panel</option>
                                <option value="1">Bottom panel</option>
                            </select>
                        </div>
                        <div class="row">
                            <label for="rotate_top">Top panel</label>
                            <select id="rotate_top"><option value="0"></option><option value="1"></option></select>
                        </div>
                        <div class="row">
                            <label for="rotate_bottom">Bottom panel</label>
                            <select id="rotate_bottom"><option value="0"></option><option value="1"></option></select>
                        </div>
                    </div>
                    <div class="row">
                        <label for="sacn_start">Starting universe</label>
                        <input id="sacn_start" data-key="start_universe" type="number" min="1" required>
                        <button type="submit">Save</button>
                    </div>
                    <div class="row"><label>Universe range</label><output></output></div>
                    <small role="status"></small>
                </form>
            `;
            div.querySelector("h2").textContent = name;
            const input = div.querySelector("#sacn_start");
            const panels = div.querySelector("#panels");
            const first = div.querySelector("#first_panel");
            const top = div.querySelector("#rotate_top");
            const bottom = div.querySelector("#rotate_bottom");
            const status = div.querySelector("small");
            const save = div.querySelector("button");
            function update() {
                const dual = panels.value !== "1";
                const portrait = panels.value === "3";
                first.options[0].text = portrait ? "Left panel" : "Top panel";
                first.options[1].text = portrait ? "Right panel" : "Bottom panel";
                for (const tile of [top, bottom]) {
                    tile.labels[0].textContent = tile === top ? first.options[0].text : first.options[1].text;
                    tile.options[0].text = portrait ? "90 degrees clockwise" : "Upright";
                    tile.options[1].text = portrait ? "90 degrees counterclockwise" : "180 degrees";
                }
                const count = dual ? 25 : 13;
                div.querySelector(".wiring").hidden = !dual;
                input.max = 64000 - count;
                const start = input.valueAsNumber;
                div.querySelector("output").textContent = input.validity.valid
                    ? start + " to " + (start + count - 1) : "";
            }
            function fill(data) {
                input.value = data.start_universe;
                panels.value = data.panel_count === 2 && (data.panel_wiring & 8) ? "3" : data.panel_count;
                first.value = data.panel_wiring & 1;
                top.value = (data.panel_wiring >> 1) & 1;
                bottom.value = (data.panel_wiring >> 2) & 1;
                status.textContent = data.reboot_required
                    ? "Saved. Reboot to change panel count. Still using " + data.universe_count + " universes."
                    : "Rotations are viewed from the front. Wiring applies on Save. Reboot after changing panel count.";
                update();
            }
            input.oninput = update;
            panels.onchange = () => {
                if (panels.value === "3") first.value = "1";
                update();
            };
            div.querySelector("form").onsubmit = async event => {
                event.preventDefault();
                save.disabled = true;
                const values = {
                    start_universe: input.valueAsNumber,
                    panel_count: panels.value === "1" ? 1 : 2,
                    panel_wiring: Number(first.value) | (Number(top.value) << 1) | (Number(bottom.value) << 2) |
                        (panels.value === "3" ? 8 : 0)
                };
                const ok = await postJSON(path, values);
                const data = ok && await getJSON(path);
                if (data && Object.keys(values).every(k => values[k] === data[k])) fill(data);
                else status.textContent = "Save unconfirmed. Check the universe range and try again.";
                save.disabled = false;
            };
            document.getElementById("modules").appendChild(div);
            fill(json);
            return;
        }

        const keys = Object.keys(json).filter(function(k) {
            return k.indexOf("priority_port_") === 0;
        });

        if (!keys.length) return;

        const div = document.createElement("div");
        div.className = "card";
        div.innerHTML = `
            <h2>${name}</h2>
            <form>
                <div class="row">
                    <label>Priority</label>
                    <div class="ports"></div>
                </div>
                <div class="row">
                    <label></label>
                    <button type="submit">Save</button>
                </div>
            </form>
        `;

        document.getElementById("modules").appendChild(div);

        const portsContainer = div.querySelector(".ports");
        for (let i = 0; i < keys.length; i++) {
            const key = keys[i];
            const suffix = key.substring(key.length - 1).toUpperCase();

            const portDiv = document.createElement("div");
            portDiv.className = "port";
            portDiv.innerHTML = `
                <span>${suffix}</span>
                <input type='number' min='100' max='200' required data-key='${key}'>
            `;
            portsContainer.appendChild(portDiv);
        }

        div.querySelector("form").onsubmit = () => {
            saveDataKeyForm(path, div);
            return false;
        };

        fillDataKeys(div, json);
    }
};
