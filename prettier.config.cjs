/** @type {import("prettier").Config} */
const config = {
    tabWidth: 4, // Matches '@stylistic/indent': ['error', 4]
    singleQuote: true, // Matches '@stylistic/quotes': ['error', 'single']
    semi: true, // Matches '@stylistic/semi': ['error', 'always']
    jsxSingleQuote: true, // Matches '@stylistic/jsx-quotes': ['error', 'prefer-single']
    trailingComma: 'all',
    bracketSpacing: true,
    bracketSameLine: true,
    arrowParens: 'avoid',
    printWidth: 200,
    endOfLine: 'lf',
    plugins: [],
};

module.exports = config;
