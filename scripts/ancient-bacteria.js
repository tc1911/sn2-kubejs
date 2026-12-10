// 远古细菌：塑钢锭 + 阿克苏姆锭 + 传导晶体 + 生物搪瓷 各 1 个。
// 运行时克隆的配方进不了合成界面，所以直接改造「基础急救包」这条现有配方。

function itemPath(name) {
  var all = sn2.itemNames();
  for (var i = 0; i < all.length; i++) {
    if (all[i].indexOf('DA_' + name + '_ItemType') >= 0) {
      return all[i];
    }
  }
  return name;
}

var requirements = [
  { item: itemPath('PlasteelIngot'), count: 1 },
  { item: itemPath('AxumAlloyIngot'), count: 1 },
  { item: itemPath('ConduitCrystal'), count: 1 },
  { item: itemPath('Enamel'), count: 1 }
];

sn2.setName('DA_BasicFirstAidKitRecipe', '远古细菌');
sn2.setTime('DA_BasicFirstAidKitRecipe', 60);
sn2.setRequirements('DA_BasicFirstAidKitRecipe', requirements);
sn2.setOutputs('DA_BasicFirstAidKitRecipe', [
  { item: '/Game/Data/ItemType/Resource/DA_AxumBioprintCulture_ItemType', count: 1 }
]);
