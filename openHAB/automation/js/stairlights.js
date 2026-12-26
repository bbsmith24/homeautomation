// StairLights_V5: keep the pattern drop-down in step with the controller's setup file.
//
// The controller publishes its list, retained, on Stair_Lights/PatternList as
// "0=Solid colour,1=Chase up,2=Hold amber" - already openHAB's command description option
// format. This copies it into StairLights_Pattern's commandDescription metadata, so the UI
// and the sitemap's Selection show the pattern names and send the number.
//
// Needs the JavaScript Scripting add-on (openHAB 4.x).

const PATTERN_ITEM = "StairLights_Pattern";
const LIST_ITEM = "StairLights_PatternList";

function applyPatternList(list) {
  if (!list || list === "NULL" || list === "UNDEF") {
    return;
  }
  const config = { options: list };
  if (items.metadata && items.metadata.replaceMetadata) {
    // openhab-js 5 (openHAB 4.1 and later)
    items.metadata.replaceMetadata(PATTERN_ITEM, "commandDescription", "", config);
  } else {
    // older openhab-js
    items.getItem(PATTERN_ITEM).replaceMetadata("commandDescription", "", config);
  }
  console.info(`Stair light patterns: ${list}`);
}

rules.JSRule({
  name: "Stair light pattern list",
  description: "Copies Stair_Lights/PatternList into the pattern item's drop-down options",
  triggers: [
    triggers.ItemStateChangeTrigger(LIST_ITEM),
    // the retained message can arrive before this rule loads - pick it up at startup too
    triggers.SystemStartlevelTrigger(100),
  ],
  execute: (event) => {
    applyPatternList(items.getItem(LIST_ITEM).state);
  },
});
