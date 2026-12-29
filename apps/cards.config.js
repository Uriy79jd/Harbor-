// Compiles the widgets of an app alone, as the system wants them besides the rest: build.py takes this in the place of the compiler's own webpack.config.js.
const loader = process.cwd();
module.exports = (env, argv) => {
  const config = require(loader + '/webpack.config.js')(env, argv), { projectConfig } = require(loader + '/main.js');
  projectConfig.widgetCompile = true;
  config.entry = projectConfig.entryObj = projectConfig.cardEntryObj;
  return config;
};
