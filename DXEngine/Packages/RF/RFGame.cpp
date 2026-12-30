
#include "Precomp.h"
#include "RFGame.h"
#include "Engine.h"
#include "Package/PackageManager.h"
#include "Packages/Core/UClass.h"
#include "Packages/Core/UFunction.h"
#include "Packages/Core/Properties/UObjectProperty.h"
#include "Packages/Core/Properties/UStrProperty.h"
#include "Packages/Core/Properties/UStructProperty.h"
#include "Packages/Engine/UViewport.h"
#include "Packages/Engine/UConsole.h"
#include "Packages/Engine/Resources/Level/ULevel.h"
#include "Packages/Extension/UPlayerPawnExt.h"
#include "Packages/Extension/Windows/UWindow.h"
#include "Packages/Extension/Windows/TabGroup/URootWindow.h"
#include "Utils/StrTools.h"
#include "VM/ScriptCall.h"

bool RFGameEngine::Active()
{
	static int active = -1;
	if (active < 0)
	{
		const std::string name = engine->packages->GetIniValue("system", "Engine.Engine", "GameEngine", "Engine.GameEngine");
		active = StrTools::equals_ignore_case(name, "Revision.RevGameEngine") || StrTools::equals_ignore_case(name, "RF.RFGameEngine") ? 1 : 0;
	}
	return active == 1;
}

void RFGameEngine::MutateNewChild(UWindow* parent, UClass*& cls)
{
	URootWindow* root = Active() ? parent->GetRootWindow() : nullptr;
	if (!root || !FindEventFunction(root, "MutateNewChild"))
		return;
	UObject* designated = cls;
	CallEvent(root, "MutateNewChild", { ExpressionValue::ObjectValue(parent), ExpressionValue::Variable(&designated, engine->objprop) });
	cls = UObject::TryCast<UClass>(designated);
}

void RFGameEngine::ModifyNewChild(UWindow* parent, UWindow* child)
{
	URootWindow* root = Active() ? parent->GetRootWindow() : nullptr;
	if (root && FindEventFunction(root, "ModifyNewChild"))
		CallEvent(root, "ModifyNewChild", { ExpressionValue::ObjectValue(parent), ExpressionValue::ObjectValue(child) });
}

int RFGameEngine::UIScale(int width, int height)
{
	if (!Active() || !engine->viewport || !engine->dxRootWindow)
		return 0;

	// The root class's divisors and the player's ScaleMode, found once for
	// each class
	URootWindow* root = engine->dxRootWindow;
	static UClass* rootClass = nullptr;
	static bool scales = false;
	static PropertyDataOffset horizontal, vertical, relaxed;
	if (rootClass != root->Class)
	{
		rootClass = root->Class;
		scales = rootClass->GetProperty("HorizontalDivisor") && rootClass->GetProperty("VerticalDivisor") && rootClass->GetProperty("VerticalRelaxedDivisor");
		if (scales)
		{
			horizontal = rootClass->GetPropertyDataOffset("HorizontalDivisor");
			vertical = rootClass->GetPropertyDataOffset("VerticalDivisor");
			relaxed = rootClass->GetPropertyDataOffset("VerticalRelaxedDivisor");
		}
	}
	if (!scales)
		return 0;

	int scaleMode = 0;
	if (UPlayerPawn* player = engine->viewport->Actor())
	{
		static UClass* playerClass = nullptr;
		static bool hasMode = false;
		static PropertyDataOffset mode;
		if (playerClass != player->Class)
		{
			playerClass = player->Class;
			hasMode = playerClass->GetProperty("ScaleMode") != nullptr;
			if (hasMode)
				mode = playerClass->GetPropertyDataOffset("ScaleMode");
		}
		// The intro at one, whatever the player's
		if (player->XLevel() && player->XLevel()->Outer() && player->XLevel()->Outer()->Name == "00_Intro")
			scaleMode = 1;
		else if (hasMode)
			scaleMode = player->Value<int>(mode);
	}

	const float across = root->Value<float>(horizontal);
	const float down = root->Value<float>(scaleMode == -1 ? relaxed : vertical);
	if (across <= 0.0f || down <= 0.0f)
		return 0;
	int scale = std::max(std::min((int)(width / across), (int)(height / down)), 1);
	if (scaleMode > 0 && scaleMode < scale)
		scale = scaleMode;
	return scale;
}

bool RFGameEngine::PrePaintProgress(const std::string& url, vec3& flashFog, vec3& flashScale)
{
	UFunction* func = Active() && engine->console ? FindEventFunction(engine->console, "PrePaintProgress") : nullptr;
	if (!func || func->Properties.size() < 3 || !FindEventFunction(engine->console, "PaintProgress"))
		return false;
	UStructProperty* fogProperty = UObject::TryCast<UStructProperty>(func->Properties[1]);
	if (!fogProperty)
		return false;
	engine->vecprop->Struct = fogProperty->Struct;
	CallEvent(engine->console, "PrePaintProgress", {
		ExpressionValue::StringValue(url),
		ExpressionValue::Variable(&flashFog, engine->vecprop),
		ExpressionValue::Variable(&flashScale, engine->vecprop)
		});
	return true;
}
