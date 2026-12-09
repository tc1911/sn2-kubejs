// Minimal startup script: no recipe edits, just prove the engine is wired.
sn2.log('kubejs ready; recipes=' + sn2.recipeCount());

sn2.onCraftStart(function (recipe) {
  sn2.log('craft start: ' + recipe.name);
});
