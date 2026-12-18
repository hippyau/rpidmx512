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
                                 new Option("Blackout", "off"),
                                 new Option("White at panel brightness", "on"));
            mode.parentElement.insertAdjacentHTML("afterend", `
                <div class="row"><label>Signal loss</label>
                    <span>After ${json.failsafe_timeout_ms / 1000} s without data or on stream termination</span>
                </div>
                <div class="row"><label for="panel_brightness">Panel brightness (%)</label>
                    <input id="panel_brightness" data-key="panel_brightness" type="number" min="1" max="100" required>
                </div>
                <div class="row"><label>Panel output</label>
                    <output></output><button type="button">Refresh</button>
                </div>
            `);
            const showState = data => {
                form.querySelector("output").textContent = data
                    ? data.panel_state + " (peak " + data.panel_peak + "/255)" : "Unavailable";
            };
            showState(json);
            form.querySelector('button[type="button"]').onclick = async () => showState(await getJSON(path));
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
        form.onsubmit = () => {
            saveDataKeyForm(path, div, isPanel ? {
                afterPost: () => form.querySelector('button[type="button"]').click()
            } : {});
            return false;
        };

        fillDataKeys(div, json);
    }
};
