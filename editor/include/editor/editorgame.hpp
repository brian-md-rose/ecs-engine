#pragma once

#include <chrono>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "application/application.hpp"
#include "application/scheduledgame.hpp"
#include "data/table.hpp"
#include "ecs/entity.hpp"
#include "editor/assetthumbnails.hpp"
#include "editor/editor.hpp"
#include "editor/entitypanels.hpp"
#include "editor/gridtool.hpp"
#include "editor/prefabs.hpp"
#include "editor/profilerpanel.hpp"
#include "editor/tablegrid.hpp"
#include "editor/tableedit.hpp"
#include "editor/viewport.hpp"
#include "graphics/renderer.hpp"

struct ImDrawList;

namespace engine::editor
{
	// What a game gives the standalone editor.
	struct EditorGameConfig
	{
		// Makes a fresh game, as it would start. Called for the edit world once, and again for each Play. Return
		// null if it couldn't be made. The editor empties the new game's world of entities first and fills it from
		// the scene, so the game's resources and systems are all that is used. The game should not write to disk
		// by itself (a save file), since several are made and thrown away.
		std::function<std::unique_ptr<application::ScheduledGame>()> makeGame;

		// Called after a scene is loaded into a world (the edit world on New and Open, the play world on Play),
		// for whatever a game does with its entities after loading, such as looking up atlas pictures by name.
		std::function<void(ecs::World&)> afterLoad;

		// Where scenes (.json files) are listed for Open, and written for Save.
		std::filesystem::path sceneFolder;
		// The assets folder the Assets panel lists and the Inspector's asset pick-lists read (sprites, fonts, sounds).
		// Empty, the default, adds no panel.
		std::filesystem::path assetFolder = {};
		// Where a sprite name is in the world's atlas (nothing if it can't be drawn), for the Sprite component's source
		// picker. Empty, the default, leaves Sprite::source as raw numbers.
		std::function<std::optional<graphics::PixelRect>(ecs::World&, const std::string&)> spriteRect = nullptr;

		// A text file where the names of the scenes last opened or saved are kept, newest first, so the editor can
		// reopen the last one at the next start and list the rest under Open recent. Empty keeps none.
		std::filesystem::path recentFile = {};

		// A folder where unsaved changes are written every autosaveSeconds while there are any, one file per scene,
		// so a crash costs a minute at most. When a scene is opened and its autosave is newer than the file, the
		// editor offers to restore it. The autosave is deleted when the scene is saved, replaced or New is chosen.
		// Keep it outside the scene folder, which is often committed. Empty keeps no autosaves.
		std::filesystem::path autosaveFolder = {};
		double autosaveSeconds = 60.0;

		// A scene in sceneFolder to open at start instead of the last one (".json" is added if missing), such as one
		// named on the command line. If it can't be opened the message says so and the editor starts on a new scene.
		std::string openOnStart = {};

		// A game's data tables (engine::data) and the folder they load from, for the Data tables panel: a read-only view
		// of every table's rows, with a filter and a Reload button. The editor also looks at the files about once a
		// second and reloads them when one changed (the tables keep their old rows if the new files have mistakes), and
		// puts what is wrong in the Issues panel. Null, the default, adds no panel. The tables must outlive the editor.
		data::DataTables* dataTables = nullptr;
		std::filesystem::path dataFolder = {};

		// A content check the Issues panel offers as a "Check content" button: the game's own
		// content::Validator::Run, or any function that returns what it found (docs/content-check.md). Null, the
		// default, adds no button.
		std::function<ecs::Issues()> contentCheck = nullptr;

		// Called on the play world after its scene is loaded and afterLoad has run, before its first update, for a game
		// that needs to start itself on what the scene holds (Tangle Run starts on its maze when the scene is one).
		// Returns what is wrong, if the scene can't be played (shown in the menu bar, and Play does not start), or an
		// empty string. No hook leaves the game to start as it would.
		std::function<std::string(ecs::World&)> onPlay = nullptr;

		// Called right after onPlay for "Play Open Scene" (the menu's default, and F5): the game should start on what the scene
		// holds and not put its own start screen on top of it (Tangle Run skips its title screen). Same return as onPlay.
		// "Play From Start", or no hook, leaves the game to start as it would.
		std::function<std::string(ecs::World&)> onPlayOpenScene = nullptr;

		// Called after onPlay, only for Play from here (a right click on a grid cell in the Viewport): puts the game's
		// start at that cell. Returns what is wrong with starting there, or an empty string. Without it Play from here
		// is not offered.
		std::function<std::string(ecs::World&, GridCell)> onPlayFrom = nullptr;

		// A game's own additions to the editor, for the registration block in its editor's main (see PanelState for
		// what each does): a widget per component for the Inspector, commands in the Inspector's component menu and
		// the Hierarchy's entity menu, and menu items.
		std::unordered_map<std::string, std::function<void(ecs::Registry&, ecs::Entity)>> inspectors = {};
		std::vector<PanelState::Command> componentCommands = {};
		std::vector<PanelState::Command> entityCommands = {};
		// Called inside the menu bar (after Edit) while editing, with the edit world, to add the game's own menus and
		// items with ImGui::BeginMenu and ImGui::MenuItem. A change it makes is a change like any other: it is undone
		// by Undo and marks the scene as unsaved.
		std::function<void(ecs::World&)> menu = nullptr;

		// Paints a scene made of grid cells (a maze). The Viewport shows its palette while editing a scene it applies
		// to.
		GridTool gridTool = {};
	};

	// The standalone editor as a Game: it holds an edit world, a copy of the game with the scene being edited and
	// no systems running, and draws it. Play saves the entities to a snapshot, makes a second copy of the game with
	// the snapshot loaded, and runs that; Stop throws it away, so the edit world is as it was. The Hierarchy and
	// Inspector show whichever world is current (changes made while playing are lost at Stop).
	//
	// Scene menu: New, Open (the .json files in sceneFolder), Save, Save as; a Play or Stop item; and a "*" beside the
	// scene's name when it has changes that are not saved. Give the Editor to Application::SetEditorHost, make it
	// visible, and run this as the Game.
	class EditorGame final : public application::Game
	{
		enum class Action
		{
			None,
			New,
			Open
		};
		enum class Dialog
		{
			None,
			ConfirmDiscard,
			SaveAs,
			SavePrefab,
			UpdateScenes,
			Recover
		};

		bool BeginPlay(); // starts Play with playFrom as it is

		Editor& editor;
		EditorGameConfig config;
		std::unique_ptr<application::ScheduledGame> edit;
		std::unique_ptr<application::ScheduledGame> play;
		std::shared_ptr<PanelState> panels;

		std::string sceneName; // the file name of the open scene, empty for a new one
		std::chrono::steady_clock::time_point lastAutosave = std::chrono::steady_clock::now();
		bool autosaveWritten = false;    // an autosave of the open scene may be on disk
		std::vector<std::string> recent; // scene file names last opened or saved, newest first
		std::string savedText;           // the scene as last saved or loaded, to see changes against
		bool dirty = false;
		int framesSinceCheck = 0;
		std::string message; // the last problem, shown in the menu bar
		std::string loggedMessage; // the problem last written to the Console, so each is logged once

		// Something that went well (saved, reloaded): written to the Console, not kept in the menu bar. Like the message it
		// replaces, it clears an earlier problem from the menu bar.
		void Note(const std::string& text);

		// Everything the last load, save or Play start reported, for the Issues panel (the menu bar only has room for
		// the first). Errors first, then warnings.
		struct ShownIssue
		{
			bool error = false;
			std::string path;
			std::string message;
		};
		std::string issuesSource; // what the issues are about, such as "opening level1.json"
		double dataLookTimer = 0.0;     // seconds since the data files were last looked at
		int dataTable = 0;              // the table the Data tables panel shows
		std::string dataFilter;         // the Data tables panel's row filter
		std::uint64_t gridGeneration = ~std::uint64_t{0}; // the tables' generation dataGrid was built from
		int gridTable = -1;             // the table dataGrid shows
		TableGrid dataGrid;
		std::vector<std::size_t> dataShown; // the rows of dataGrid that match dataFilter
		std::string dataShownFilter;        // the filter dataShown was worked out for
		bool dataShownStale = true;
		std::optional<TableEdit> dataEdit; // the table being edited in the Data tables panel, if any
		int dataEditRow = -1;              // the selected row of dataEdit
		std::uint64_t dataEditGeneration = 0; // the tables' generation dataEdit was opened at
		int dataCellRow = -1;              // the cell being typed in, if any
		int dataCellColumn = -1;
		std::string dataCellText;
		std::string dataEditError;         // why the last edit was refused
		std::vector<ShownIssue> shownIssues;
		Action pendingAction = Action::None;
		std::string pendingName;
		Dialog dialog = Dialog::None;
		bool openDialog = false; // the popup still has to be opened
		std::string saveAsName;
		std::string prefabName; // what the Save prefab window holds
		std::vector<SceneFileUpdate> sceneUpdates; // what the Update copies window lists
		PrefabOverrides overrideCache; // the Inspector's prefab view of overrideEntity, kept for a few frames
		ecs::Entity overrideEntity = ecs::Entity::Null;
		int overrideAge = 0;

		std::shared_ptr<AssetThumbnails>
		    thumbnails;                     // the Assets panel's sprite pictures; null without an assets folder
		std::shared_ptr<Profiler> profiler; // fed the game's Update time for the Profiler panel

		// The viewport: the game is drawn into target (as big as the game's logical screen) and the Viewport panel
		// shows it, panned and zoomed. The renderer owns the texture, so it is never freed here.
		graphics::TextureId target = graphics::kNoTexture;
		int targetWidth = 0;
		int targetHeight = 0;
		SDL_Texture* targetHandle = nullptr;
		ViewTransform view;
		// The Game panel: the playing game, drawn into its own picture while the Viewport keeps showing and editing the
		// scene. split is true while a game is played and the Game panel is shown; then the Inspector, Hierarchy and
		// every edit work on the edit world, and the play world only runs.
		graphics::TextureId gameTarget = graphics::kNoTexture;
		int gameTargetWidth = 0;
		int gameTargetHeight = 0;
		SDL_Texture* gameTargetHandle = nullptr;
		ViewTransform gameView;
		bool split = false;
		bool gameDrawn = false;  // the Game panel was drawn since the last Render
		bool gameActive = false; // the Game panel had the pointer or focus last frame (the game gets the keys then)
		bool showGizmos = true;  // the selection outline and gizmo are drawn on the Viewport
		bool showSnapGrid = false; // lines at every snap size are drawn over the Viewport
		// The grid tool's brush: select (the usual click and drag), a palette entry (its index), or erase.
		static constexpr std::size_t kRecentScenes = 8; // how many scene names are kept
		static constexpr int kBrushSelect = -1;
		static constexpr int kBrushErase = -2;
		static constexpr int kBrushCopy = -3;  // drag a rectangle of cells to copy it as a stamp
		static constexpr int kBrushStamp = -4; // click to put the copied cells down
		int brush = kBrushSelect;
		std::vector<char> overlayOn; // which of the grid tool's overlays are switched on
		GridShape gridShape = GridShape::Freehand; // how a palette brush or the eraser is dragged
		std::optional<GridCell> shapeStart;        // where a line, rectangle or copy drag began
		GridStamp stamp;                           // the cells last copied
		bool stroking = false;                     // a paint or erase drag is in progress
		std::string gridProblems;                  // the grid tool's problem line, kept until the scene changes
		bool problemsStale = true;
		std::optional<GridCell> lastCell;        // the cell the stroke last touched, so a fast drag leaves no gaps
		PlayMouse playMouse;                     // the mouse the playing game sees, from the pointer over the viewport
		bool mouseFed = false;                   // the viewport fed playMouse since the last game update
		bool playPaused = false;                 // Play is frozen (Step runs one update)
		int playSteps = 0;                       // one-update steps asked for while paused
		float playSpeed = 1.0F;                  // how fast the game runs, 1 = real time
		bool playMuted = false;                  // the game is given no audio device
		bool playOpenScene = true;               // this Play is "Play Open Scene", not "Play From Start"
		std::optional<GridCell> playFrom;        // where the Play being started, or the running one, starts the game
		std::optional<GridCell> pendingPlayFrom; // asked for by the Viewport menu, started at the next shortcut pass
		std::optional<GridCell> contextCell;     // the cell the Viewport menu was opened on
		// Undo: the scene as text after each finished change (a drag, a typed value, a menu click), oldest first;
		// historyPos is the one the world is at. Undo and Redo reload the neighbour, which re-creates the entities
		// (their ids change, the selection is kept by position).
		std::vector<std::string> history;
		std::size_t historyPos = 0;
		bool wasBusy = false; // the pointer or a widget was in use last frame

		void ResetHistory();
		void Commit(const std::string& text);
		bool GoTo(std::size_t position);
		bool movingSelected = false; // a drag that began on an entity is moving it
		struct DraggedEntity
		{
			ecs::Entity entity;
			graphics::Position start; // where it was when the drag began (MovablePosition)
			float rotation = 0;       // and how it was turned and stretched (MovableRotation, MovableScale)
			graphics::Scale scale{};
		};
		std::vector<DraggedEntity> dragged;          // what a drag in the Viewport is moving
		GizmoHandle gizmoHandle = GizmoHandle::None; // the gizmo handle being dragged
		GizmoHandle gizmoHover = GizmoHandle::None;  // the one under the pointer, for its highlight
		graphics::Position dragPixels{};             // how far the pointer has moved since it began, in picture pixels
		graphics::Position dragWindow{};             // the same in window pixels, which a scale drag measures
		float dragDegrees = 0;                       // how far a rotate drag has turned, clockwise
		GizmoTool gizmoTool = GizmoTool::Translate;  // which gizmo the selection has (W, E and R pick them)
		std::optional<graphics::Position> boxStart;  // where a box selection began, in picture pixels
		ecs::Entity collapseTo =
		    ecs::Entity::Null;            // a click on part of a multiple selection narrows to this on release
		std::vector<ecs::Entity> boxBase; // what was selected when the box began, kept if it adds
		bool snapToGrid = false;          // moves land on multiples of snapSize (Ctrl flips this while dragging)
		int snapSize = 8;
		bool viewportActive = false; // the Viewport had the pointer or focus last frame (arrow keys nudge only then)
		bool navigationClearedForPlay = false; // Play turned ImGui keyboard navigation off, so it turns it back on
		ecs::Entity shownSelection =
		    ecs::Entity::Null; // the selection the viewport last looked at, to scroll to a new one

		[[nodiscard]] graphics::Camera CurrentCamera();
		void DrawViewport();
		void DrawGame();
		[[nodiscard]] bool Editing() const noexcept { return !play || split; } // the edit world can be changed
		// Prefabs (docs/editor.md): the folder, a copy at a point, and the Edit > Prefab menu's items.
		[[nodiscard]] std::filesystem::path PrefabsFolder() const;
		void PutPrefab(const std::string& name, graphics::Position at);
		bool SavePrefabAs(const std::string& name);
		void ApplySelectedPrefab();
		void UpdateOpenSceneCopies();
		void RevertSelectedPrefab();
		// What the Assets panel dropped on the Viewport this frame: a sprite becomes an entity at the pointer, a scene
		// opens.
		void TakeAssetDrop(graphics::Position origin);
		void DrawIssues();
		void DrawSceneSettings();
		void DrawDataTables();
		[[nodiscard]] std::filesystem::path AutosavePath() const;
		void DropAutosave();
		void OfferRecovery();
		void ShowIssues(const std::string& source, const ecs::Issues& issues);
		void DrawDataTableEdit(data::DataTables& tables);
		bool OpenDataEdit(const data::DataTables& tables);
		void ResetDataEditView();
		void PaintStroke(const GridInfo& grid, graphics::Position origin, ImDrawList* draw);
		void DrawGridOverlays(const GridInfo& grid, graphics::Position origin, ImDrawList* draw);

		[[nodiscard]] ecs::World& CurrentWorld() { return play && !split ? play->world : edit->world; }
		[[nodiscard]] std::string SceneText();
		void ClearWorld(ecs::World& world);
		void Perform(Action action, const std::string& name);
		void Request(Action action, const std::string& name);
		void DrawMenuBar();
		void DrawDialogs();
		void SaveOrAsk();
		void HandleShortcuts();
		void Remember(std::string name);
		void CopySelection();
		void PasteClipboard();

	public:
		EditorGame(Editor& editorToUse, EditorGameConfig configToUse);
		// The Editor keeps callbacks into this object (menu bar, panels), so destroy it only once the Editor is no
		// longer drawing; the menu bar is unhooked here, the panels stay (they are the Editor's).
		~EditorGame() override;
		EditorGame(const EditorGame&) = delete;
		EditorGame& operator=(const EditorGame&) = delete;

		// False if the game couldn't be made; don't run it.
		[[nodiscard]] bool IsValid() const noexcept { return edit != nullptr; }

		// ---- the scene (edit mode) ----
		void NewScene();
		// Loads folder/name into the edit world. False, with the reason in Message(), and the world untouched, if
		// it can't be read or has errors.
		bool OpenScene(const std::string& name);
		bool SaveScene();                          // to the open scene's file; false if there is none yet
		bool SaveSceneAs(const std::string& name); // ".json" is added if missing
		[[nodiscard]] const std::string& SceneName() const noexcept { return sceneName; }
		// True if the scene has changes since it was saved or loaded. Checked every few frames while editing.
		[[nodiscard]] bool IsDirty() const noexcept { return dirty; }
		void CheckDirty(); // looks now, instead of waiting for the next check

		// ---- undo ----
		// Each change you finish (not each frame of a drag) is one step; at most 100 are kept, and New and Open start
		// again. Not while playing.
		bool Undo();
		bool Redo();
		[[nodiscard]] bool CanUndo() const noexcept { return Editing() && historyPos > 0; }
		[[nodiscard]] bool CanRedo() const noexcept { return Editing() && historyPos + 1 < history.size(); }

		// ---- play ----
		bool StartPlay(bool openScene = true); // false: Play From Start, the game's own start screen
		// Play with the game starting at the grid cell (needs EditorGameConfig::onPlayFrom). Restart plays from it
		// again.
		bool StartPlayFrom(GridCell cell);
		void StopPlay();
		// Stops and starts again from the edit world as it is now. False if not playing, or if it can't start.
		bool RestartPlay();
		[[nodiscard]] bool IsPlaying() const noexcept { return play != nullptr; }
		// Pause freezes the game (the Hierarchy and Inspector still show it); Step then runs one update. Speed scales
		// the time given to each update (1 = real time), and Mute keeps the game from making sound. All three are for
		// Play only.
		void SetPlayPaused(bool paused) noexcept { playPaused = paused; }
		[[nodiscard]] bool PlayPaused() const noexcept { return playPaused; }
		void StepPlay() noexcept
		{
			if (play)
			{
				playPaused = true;
				++playSteps;
			}
		}
		void SetPlaySpeed(float speed) noexcept { playSpeed = speed < 0.05F ? 0.05F : (speed > 8.0F ? 8.0F : speed); }
		[[nodiscard]] float PlaySpeed() const noexcept { return playSpeed; }
		void SetPlayMuted(bool muted) noexcept { playMuted = muted; }
		[[nodiscard]] bool PlayMuted() const noexcept { return playMuted; }
		[[nodiscard]] bool PlayOpenScene() const noexcept { return playOpenScene; }

		[[nodiscard]] ecs::World& EditWorld() { return edit->world; }
		[[nodiscard]] ecs::World* PlayWorld() { return play ? &play->world : nullptr; }
		[[nodiscard]] const std::string& Message() const noexcept { return message; }
		// ---- autosave ----
		// Writes the scene to the autosave folder if it has unsaved changes. True if a file was written.
		bool WriteAutosave();
		// True while the editor is asking whether to bring back an autosave that is newer than the scene's file.
		[[nodiscard]] bool RecoveryOffered() const noexcept { return dialog == Dialog::Recover; }
		bool AcceptRecovery();  // replaces the scene with the autosave, which stays unsaved; false if it can't load
		void DeclineRecovery(); // deletes the autosave

		// How many problems the Issues panel lists: those of the last open, save or Play start.
		[[nodiscard]] std::size_t IssueCount() const noexcept { return shownIssues.size(); }
		// True once the game has been drawn into the viewport's picture (false if the renderer couldn't make one).
		[[nodiscard]] bool HasViewportPicture() const noexcept { return targetHandle != nullptr; }
		[[nodiscard]] ViewTransform& View() noexcept { return view; }
		// The selection the Hierarchy, Inspector and Viewport share.
		[[nodiscard]] PanelState& Selection() noexcept { return *panels; }

		// Game:
		void Update(double dt, const input::Input& input, audio::AudioDevice* audio) override;
		void Render(graphics::Renderer& renderer, double alpha) override;
		[[nodiscard]] bool ShowSystemCursor() const override;
		[[nodiscard]] application::DisplayLink Display() override;
	};
} // namespace engine::editor
