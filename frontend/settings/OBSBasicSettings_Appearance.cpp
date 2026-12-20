#include "OBSBasicSettings.hpp"

#include <OBSApp.hpp>
#include <utility/platform.hpp>

#include <qt-wrappers.hpp>

#include <QColorDialog>
#include <QPainter>
#include <QPixmap>

namespace {
struct AccentPreset {
	const char *localeKey;
	const char *color;
};

/* Apple-style system colours */
constexpr AccentPreset accentPresets[] = {
	{"Basic.Settings.Appearance.General.Accent.Blue", "#0A84FF"},
	{"Basic.Settings.Appearance.General.Accent.Purple", "#BF5AF2"},
	{"Basic.Settings.Appearance.General.Accent.Pink", "#FF375F"},
	{"Basic.Settings.Appearance.General.Accent.Red", "#FF453A"},
	{"Basic.Settings.Appearance.General.Accent.Orange", "#FF9F0A"},
	{"Basic.Settings.Appearance.General.Accent.Yellow", "#FFD60A"},
	{"Basic.Settings.Appearance.General.Accent.Green", "#30D158"},
	{"Basic.Settings.Appearance.General.Accent.Teal", "#40C8E0"},
	{"Basic.Settings.Appearance.General.Accent.Graphite", "#8E8E93"},
};

QIcon accentSwatch(const QColor &color)
{
	QPixmap pixmap(32, 32);
	pixmap.fill(Qt::transparent);

	QPainter painter(&pixmap);
	painter.setRenderHint(QPainter::Antialiasing);
	painter.setPen(Qt::NoPen);
	painter.setBrush(color);
	painter.drawEllipse(2, 2, 28, 28);

	return QIcon(pixmap);
}
} // namespace

void OBSBasicSettings::InitAppearancePage()
{
	savedTheme = App()->GetTheme();
	const QString currentBaseTheme = savedTheme->isBaseTheme ? savedTheme->id : savedTheme->parent;

	for (const OBSTheme &theme : App()->GetThemes()) {
		if (theme.isBaseTheme && (HighContrastEnabled() || theme.isVisible || theme.id == currentBaseTheme)) {
			ui->theme->addItem(theme.name, theme.id);
		}
	}

	int idx = ui->theme->findData(currentBaseTheme);
	if (idx != -1) {
		ui->theme->setCurrentIndex(idx);
	}

	ui->themeVariant->setPlaceholderText(QTStr("Basic.Settings.Appearance.General.NoVariant"));

	ui->appearanceFontScale->setDisplayTicks(true);

	connect(ui->appearanceFontScale, &QSlider::valueChanged, ui->appearanceFontScaleText,
		[this](int value) { ui->appearanceFontScaleText->setText(QString::number(value)); });
	ui->appearanceFontScaleText->setText(QString::number(ui->appearanceFontScale->value()));

	/* Accent colour picker */
	accentColor = new QComboBox(this);
	accentColor->setObjectName("accentColor");
	accentColor->setToolTip(QTStr("Basic.Settings.Appearance.General.Accent.Tooltip"));
	for (const AccentPreset &preset : accentPresets) {
		QColor color(preset.color);
		accentColor->addItem(accentSwatch(color), QTStr(preset.localeKey), color);
	}
	/* Last item: custom colour, chosen with a colour dialog */
	accentColor->addItem(QTStr("Basic.Settings.Appearance.General.Accent.Custom"), QColor());

	QLabel *accentLabel = new QLabel(QTStr("Basic.Settings.Appearance.General.Accent"), this);
	accentLabel->setBuddy(accentColor);
	ui->formLayout_37->addRow(accentLabel, accentColor);

	connect(accentColor, &QComboBox::activated, this, [this](int index) {
		if (index == accentColor->count() - 1) {
			QColor initial = customAccentColor.isValid()
						 ? customAccentColor
						 : QColor(config_get_string(App()->GetUserConfig(), "Appearance",
									    "AccentColor"));
			QColor color = QColorDialog::getColor(initial, this,
							      QTStr("Basic.Settings.Appearance.General.Accent"));
			if (!color.isValid()) {
				/* Dialog cancelled: restore the previous selection */
				loading = true;
				SetAccentColorSelection(initial);
				loading = false;
				return;
			}
			SetCustomAccentItem(color);
		}

		if (!loading) {
			appearanceChanged = true;
			accentColor->setProperty("changed", QVariant(true));
			EnableApplyButton(true);
		}
	});

	connect(App(), &OBSApp::StyleChanged, this, &OBSBasicSettings::updateAppearanceControls);
	updateAppearanceControls();
}

void OBSBasicSettings::SetCustomAccentItem(const QColor &color)
{
	const int customIdx = accentColor->count() - 1;
	customAccentColor = color;
	accentColor->setItemData(customIdx, color);
	accentColor->setItemIcon(customIdx, accentSwatch(color));
	accentColor->setItemText(customIdx, QTStr("Basic.Settings.Appearance.General.Accent.Custom") + " (" +
						    color.name(QColor::HexRgb).toUpper() + ")");
	accentColor->setCurrentIndex(customIdx);
}

void OBSBasicSettings::SetAccentColorSelection(const QColor &color)
{
	if (!accentColor) {
		return;
	}

	for (int i = 0; i < accentColor->count() - 1; i++) {
		if (accentColor->itemData(i).value<QColor>() == color) {
			accentColor->setCurrentIndex(i);
			return;
		}
	}

	if (color.isValid()) {
		SetCustomAccentItem(color);
	} else {
		accentColor->setCurrentIndex(0);
	}
}

void OBSBasicSettings::LoadThemeList(bool reload)
{
	ProfileScope("OBSBasicSettings::LoadThemeList");

	const OBSTheme *currentTheme = App()->GetTheme();
	const QString currentBaseTheme = currentTheme->isBaseTheme ? currentTheme->id : currentTheme->parent;

	/* Nothing to do if current and last base theme were the same */
	const QString baseThemeId = ui->theme->currentData().toString();
	if (reload && baseThemeId == currentBaseTheme) {
		return;
	}

	ui->themeVariant->blockSignals(true);
	ui->themeVariant->clear();

	auto themes = App()->GetThemes();
	std::sort(themes.begin(), themes.end(), [](const OBSTheme &a, const OBSTheme &b) -> bool {
		return QString::compare(a.name, b.name, Qt::CaseInsensitive) < 0;
	});

	QString defaultVariant;
	const OBSTheme *baseTheme = App()->GetTheme(baseThemeId);

	for (const OBSTheme &theme : themes) {
		/* Skip non-visible themes */
		if (!theme.isVisible || theme.isHighContrast) {
			continue;
		}
		/* Skip non-child themes */
		if (theme.isBaseTheme || theme.parent != baseThemeId) {
			continue;
		}

		ui->themeVariant->addItem(theme.name, theme.id);
		if (baseTheme && theme.filename == baseTheme->filename) {
			defaultVariant = theme.id;
		}
	}

	int idx = ui->themeVariant->findData(currentTheme->id);
	if (idx != -1) {
		ui->themeVariant->setCurrentIndex(idx);
	}

	ui->themeVariant->setEnabled(ui->themeVariant->count() > 0);
	ui->themeVariant->blockSignals(false);
	/* If no variant is selected but variants are available set the first one. */
	if (idx == -1 && ui->themeVariant->count() > 0) {
		idx = ui->themeVariant->findData(defaultVariant);
		ui->themeVariant->setCurrentIndex(idx != -1 ? idx : 0);
	}
}

void OBSBasicSettings::LoadAppearanceSettings(bool reload)
{
	loading = true;

	LoadThemeList(reload);

	if (reload) {
		QString themeId = ui->theme->currentData().toString();
		if (ui->themeVariant->currentIndex() != -1) {
			themeId = ui->themeVariant->currentData().toString();
		}

		App()->SetTheme(themeId);
	}

	int fontScale = config_get_int(App()->GetUserConfig(), "Appearance", "FontScale");
	ui->appearanceFontScale->setValue(fontScale);

	int densityId = config_get_int(App()->GetUserConfig(), "Appearance", "Density");
	QAbstractButton *densityButton = ui->appearanceDensityButtonGroup->button(densityId);
	if (densityButton) {
		densityButton->setChecked(true);
	}
	/* Keep an unsaved accent choice when only the theme or style changed */
	if (!reload) {
		SetAccentColorSelection(QColor(config_get_string(App()->GetUserConfig(), "Appearance", "AccentColor")));
	}

	updateAppearanceControls();

	loading = false;
}

void OBSBasicSettings::SaveAppearanceSettings()
{
	config_t *config = App()->GetUserConfig();

	OBSTheme *currentTheme = App()->GetTheme();
	if (savedTheme != currentTheme) {
		config_set_string(config, "Appearance", "Theme", QT_TO_UTF8(currentTheme->id));
	}

	config_set_int(config, "Appearance", "FontScale", ui->appearanceFontScale->value());

	int densityId = ui->appearanceDensityButtonGroup->checkedId();
	config_set_int(config, "Appearance", "Density", densityId);

	if (accentColor) {
		QColor accent = accentColor->currentData().value<QColor>();
		if (accent.isValid()) {
			config_set_string(config, "Appearance", "AccentColor", QT_TO_UTF8(accent.name(QColor::HexRgb)));
		}
	}

	App()->SetTheme(currentTheme->id);
}

void OBSBasicSettings::on_theme_activated(int)
{
	LoadAppearanceSettings(true);
}

void OBSBasicSettings::on_themeVariant_activated(int)
{
	LoadAppearanceSettings(true);
}

void OBSBasicSettings::updateAppearanceControls()
{
	OBSTheme *theme = App()->GetTheme();
	enableAppearanceFontControls(theme->usesFontScale);
	enableAppearanceDensityControls(theme->usesDensity);
	if (!theme->usesFontScale || !theme->usesDensity) {
		ui->appearanceOptionsWarning->setVisible(true);
	} else {
		ui->appearanceOptionsWarning->setVisible(false);
	}
	style()->polish(ui->appearanceOptionsWarningLabel);
}

void OBSBasicSettings::enableAppearanceFontControls(bool enable)
{
	ui->appearanceFontScale->setEnabled(enable);
	ui->appearanceFontScaleText->setEnabled(enable);
}

void OBSBasicSettings::enableAppearanceDensityControls(bool enable)
{
	const QList<QAbstractButton *> buttons = ui->appearanceDensityButtonGroup->buttons();
	for (QAbstractButton *button : buttons) {
		button->setEnabled(enable);
	}
}
